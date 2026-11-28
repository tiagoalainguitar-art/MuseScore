/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Celular (Ideias > Celular): abrir a página de pareamento do cérebro, ligar ou desligar a rede de casa (ajuste `rede_local`),
 * conferir se o servidor do celular está aberto e registrar a obra aberta (id e título) para o celular mostrar o nome dela.
 *
 * O servidor do celular NÃO é aberto por aqui: ele é um programa separado (iniciar-celular.cmd, na pasta do Atelier), que o
 * cérebro nunca abre para a rede. Aqui só se confere se ele responde. Abrir um processo filho exigiria saber onde estão o Python
 * e o `uv` do cérebro (só o iniciar-atelier.ps1 sabe) e cuidar de fechá-lo junto com o MuseScore; não vale o risco.
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include "engraving/dom/masterscore.h"

#include "notation/imasternotation.h"
#include "notation/inotation.h"

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::notation;

namespace {
constexpr int CELULAR_WATCH_MS = 5000;
constexpr int CELULAR_PROBE_TIMEOUT_MS = 2000;
constexpr int MAX_TITLE_CHARS = 100;      // o cérebro recusa título com mais de 120
constexpr int MAX_REGISTERED_WORKS = 500;   // o limite do cérebro (celular.MAX_OBRAS)
}

QString AtelierBridge::celularServidor() const
{
    if (!m_celularServerKnown) {
        return tr("conferindo...");
    }
    return m_celularServerOn ? tr("ligado (porta %1)").arg(m_celularPort) : tr("desligado");
}

QString AtelierBridge::celularObra() const
{
    if (m_workId.isEmpty()) {
        return tr("Abra uma obra para ela aparecer no celular.");
    }
    if (m_celularRegisterUnsupported) {
        return tr("O nome desta obra não aparece no celular (cérebro antigo).");
    }
    if (!m_celularRegistered.startsWith(m_workId + QLatin1Char('\n'))) {
        return tr("Registrando a obra aberta no celular...");
    }
    return tr("A obra \"%1\" aparece na lista do celular.").arg(m_celularRegisteredTitle);
}

void AtelierBridge::setCelularStatus(const QString& text)
{
    if (m_celularStatus != text) {
        m_celularStatus = text;
        emit celularChanged();
    }
}

void AtelierBridge::watchCelular(bool on)
{
    if (on) {
        if (!m_celularTimer.isActive()) {
            connect(&m_celularTimer, &QTimer::timeout, this, &AtelierBridge::refreshCelular, Qt::UniqueConnection);
            m_celularTimer.start(CELULAR_WATCH_MS);
        }
        refreshCelular();
    } else {
        m_celularTimer.stop();
    }
}

void AtelierBridge::refreshCelular()
{
    callApi("GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            // Sem resposta (status 0) o ponto vermelho do painel já avisa que o cérebro está desligado.
            const QString notice = status == 0 ? QString() : apiError(status, json);
            if (m_celularNotice != notice || m_celularServerKnown) {
                m_celularNotice = notice;
                m_celularServerKnown = false;
                emit celularChanged();
            }
            return;
        }
        const QJsonObject state = json.object();
        const bool rede = state.value(QStringLiteral("rede_local")).toBool();
        if (m_celularRede != rede || !m_celularNotice.isEmpty()) {
            m_celularRede = rede;
            m_celularNotice.clear();
            emit celularChanged();
        }
        probeCelularServer(state.value(QStringLiteral("porta")).toInt(), state.value(QStringLiteral("https")).toBool());
        registerCelularWork();
    });
}

void AtelierBridge::probeCelularServer(int port, bool https)
{
    if (port <= 0) {
        return;
    }
    // O servidor do celular responde ao app (sem código) em /celular/manifest.webmanifest; só se pergunta a este computador.
    QNetworkRequest request(QUrl(QStringLiteral("%1://127.0.0.1:%2/celular/manifest.webmanifest").arg(https ? QStringLiteral("https") : QStringLiteral("http")).arg(port)));
    request.setTransferTimeout(CELULAR_PROBE_TIMEOUT_MS);
    QNetworkReply* reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply, port, https]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Certificado próprio (HTTPS): o aperto de mão falha para nós, mas é o servidor do celular que está lá.
        const bool on = status == 200 || (https && reply->error() == QNetworkReply::SslHandshakeFailedError);
        if (!m_celularServerKnown || m_celularServerOn != on || m_celularPort != port) {
            m_celularServerKnown = true;
            m_celularServerOn = on;
            m_celularPort = port;
            emit celularChanged();
        }
    });
}

void AtelierBridge::openCelularPairing()
{
    // A página mostra o QR code, o endereço e o código; só abre neste computador (127.0.0.1).
    const QString url = m_brainUrl + QStringLiteral("/celular/parear");
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        autotestLog(QStringLiteral("  [abriria o navegador] ") + url);   // o teste automático não abre o navegador do compositor
        m_autotestMemo[QStringLiteral("navegador")] = url;
        return;
    }
    const muse::Ret ret = interactive()->openUrl(QUrl(url));
    setCelularStatus(ret.success() ? tr("A página de pareamento abriu no navegador. Ela mostra o QR code e o código: não mostre o código a ninguém.")
                                   : tr("Não consegui abrir o navegador. Abra este endereço nele: %1").arg(url));
}

void AtelierBridge::setCelularRedeLocal(bool on)
{
    QJsonObject body;
    body.insert(QStringLiteral("rede_local"), on);
    callApi("PUT", QStringLiteral("/v1/celular-admin/rede"), jsonOf(body), [this, on](int status, const QJsonDocument& json) {
        if (status != 200) {
            setCelularStatus(apiError(status, json));
            refreshCelular();   // a caixa volta ao que o cérebro tem de verdade
            return;
        }
        m_celularRede = json.object().value(QStringLiteral("rede_local")).toBool(on);
        m_celularStatus = m_celularRede ? tr("Rede de casa ligada. Vale na próxima vez que o servidor do celular abrir: feche a janela dele e abra de novo.")
                                        : tr("Rede de casa desligada. Vale na próxima vez que o servidor do celular abrir: feche a janela dele e abra de novo.");
        m_celularNotice.clear();
        emit celularChanged();
    });
}

//! A obra aberta, com o `atelierId`, entra na lista de obras do celular por UMA chamada que o cérebro resolve sozinho, sob
//! trava: PUT /v1/celular-admin/obras/<id> com {"titulo"}. O cérebro troca o título se o id já está e senão acrescenta, sem mexer
//! nas outras. A ponte NUNCA usa PUT /v1/celular-admin/obras (que troca a lista inteira) nem lê a lista para juntar: dois
//! programas ou janelas ao mesmo tempo perderiam obras. Cérebro antigo (404 ou 405): não faz nada e avisa.
void AtelierBridge::registerCelularWork()
{
    if (m_workId.isEmpty() || !m_connected || m_celularRegisterUnsupported) {
        return;
    }
    QString title = workTitle().simplified();
    if (title.isEmpty()) {
        title = tr("Obra sem título");
    }
    title = title.left(MAX_TITLE_CHARS);
    const QString work = m_workId;
    const QString key = work + QLatin1Char('\n') + title;
    if (key == m_celularRegistered) {
        return;
    }
    if (m_celularRegistering) {
        m_celularRegisterAgain = true;   // a obra ou o título mudou no meio do pedido: confere de novo quando acabar
        return;
    }
    m_celularRegistering = true;
    callApi("PUT", m_celularUpsertPath + QString::fromLatin1(QUrl::toPercentEncoding(work)), jsonOf(QJsonObject { { "titulo", title } }),
            [this, key, title](int status, const QJsonDocument& json) {
        if (status == 200) {
            m_celularRegistered = key;
            m_celularRegisteredTitle = title;
            m_celularRegisterNotice.clear();
        } else if (status == 404 || status == 405) {
            // Cérebro de uma versão antiga: não sabe registrar uma obra só. Não se troca a lista inteira no lugar.
            m_celularRegisterUnsupported = true;
            m_celularRegisterNotice = tr("Este cérebro é de uma versão antiga e não mostra o nome da obra no celular. Feche tudo e abra de novo pelo atalho.");
        } else if (status != 0) {
            m_celularRegisterNotice = apiError(status, json);
        }
        emit celularChanged();
        m_celularRegistering = false;
        if (m_celularRegisterAgain) {
            m_celularRegisterAgain = false;
            registerCelularWork();
        }
    });
}

QString AtelierBridge::celularNotice() const
{
    return !m_celularNotice.isEmpty() ? m_celularNotice : m_celularRegisterNotice;
}

//! Modo "celular" (use com um cérebro de teste, porta própria e ATELIER_DADOS de teste; ver fork/LEIA-ME.md).
//! Confere, contra o cérebro de verdade: (1) a obra aberta é registrada em PUT /v1/celular-admin/obras sem apagar as outras
//! obras já registradas, e o celular a vê em GET /v1/celular/obras (com o código de pareamento); (2) mudar o título da obra
//! muda o registro (sem duplicar); (3) o ajuste rede_local liga e desliga; (4) o estado do servidor do celular bate com o que
//! o roteiro de fora preparou (ATELIER_AUTOTEST_CELULAR_SERVIDOR: o servidor deve estar aberto; ATELIER_AUTOTEST_CELULAR_PORTA:
//! a porta dele); (5) "Parear o celular" abre a página /celular/parear do cérebro.
void AtelierBridge::autotestCelularStep(const INotationPtr&)
{
    const auto log = [this](const QString& line) { autotestLog(line); };
    const auto check = [this](const QString& what, bool ok, const QString& detail = QString()) {
        autotestLog(QStringLiteral("  [%1] %2%3").arg(ok ? QStringLiteral("ok") : QStringLiteral("FALHOU"), what,
                                                      detail.isEmpty() ? QString() : QStringLiteral(": ") + detail));
    };
    const auto waitFor = [this](bool done, int maxTicks) {
        if (!done && ++m_autotestWaitTicks < maxTicks) {
            --m_autotestStep;
            return true;
        }
        m_autotestWaitTicks = 0;
        return false;
    };
    const auto finish = [this]() {
        if (testTab() >= 0) {
            emit tabRequested(testTab());   // deixa a aba pedida na tela (para a captura de tela)
        }
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
    };
    // Um pedido ao cérebro; a resposta (status e JSON) fica na memória do teste, na chave dada.
    const auto call = [this](const QString& key, const QByteArray& verb, const QString& path, const QJsonObject& body) {
        m_autotestMemo.remove(QStringLiteral("res:") + key);
        callApi(verb, path, jsonOf(body), [this, key](int status, const QJsonDocument& json) {
            m_autotestMemo[QStringLiteral("res:") + key] = QVariantMap { { "status", status }, { "json", json.object().toVariantMap() } };
        });
    };
    const auto done = [this](const QString& key) { return m_autotestMemo.contains(QStringLiteral("res:") + key); };
    const auto jsonOfRes = [this](const QString& key) { return m_autotestMemo.value(QStringLiteral("res:") + key).toMap().value("json").toMap(); };
    const auto statusOf = [this](const QString& key) { return m_autotestMemo.value(QStringLiteral("res:") + key).toMap().value("status").toInt(); };
    // As obras de uma resposta: "id|titulo".
    const auto works = [](const QVariantMap& json) {
        QStringList list;
        for (const QVariant& v : json.value("obras").toList()) {
            const QVariantMap w = v.toMap();
            list.append(w.value("id").toString() + QLatin1Char('|') + w.value("titulo").toString());
        }
        return list;
    };
    const auto setTitle = [this](const QString& title) {
        if (IMasterNotationPtr master = globalContext()->currentMasterNotation()) {
            master->masterScore()->setMetaTag(u"workTitle", muse::String::fromQString(title));
        }
    };

    switch (m_autotestStep++) {
    case 0:
        log(QStringLiteral("C0 inicio:           workId=") + m_workId + QStringLiteral(" titulo=[") + workTitle() + QStringLiteral("] conectado=")
            + (m_connected ? QStringLiteral("sim") : QStringLiteral("nao")));
        setTitle(QStringLiteral("Sinfonia do celular"));
        // Uma outra obra já registrada antes: registrar a obra aberta não pode apagá-la.
        call(QStringLiteral("antes"), "PUT", QStringLiteral("/v1/celular-admin/obras"),
             QJsonObject { { "obras", QJsonArray { QJsonObject { { "id", "obra-anterior" }, { "titulo", "Obra anterior" } } } } });
        break;
    case 1:
        if (waitFor(done(QStringLiteral("antes")), 20)) {
            return;
        }
        check(QStringLiteral("a lista de obras do celular começou só com a obra anterior"), statusOf(QStringLiteral("antes")) == 200);
        m_celularRegistered.clear();
        emit celularChanged();
        registerCelularWork();
        break;
    case 2:
        if (waitFor(!m_celularRegistered.isEmpty() && !m_celularRegistering, 20)) {
            return;
        }
        check(QStringLiteral("a obra aberta foi registrada"), m_celularRegistered == m_workId + QStringLiteral("\nSinfonia do celular"), QString(m_celularRegistered).replace(QLatin1Char('\n'), QLatin1Char('|')));
        check(QStringLiteral("a tela diz que a obra aparece no celular"), celularObra().contains(QStringLiteral("Sinfonia do celular")), celularObra());
        call(QStringLiteral("admin1"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 3: {
        if (waitFor(done(QStringLiteral("admin1")), 20)) {
            return;
        }
        const QStringList list = works(jsonOfRes(QStringLiteral("admin1")));
        log(QStringLiteral("C1 obras no cerebro:  ") + list.join(QStringLiteral("; ")));
        check(QStringLiteral("a obra aberta está na lista, com id e título"), list.contains(m_workId + QStringLiteral("|Sinfonia do celular")));
        check(QStringLiteral("a obra anterior continua na lista (a lista não foi apagada)"), list.contains(QStringLiteral("obra-anterior|Obra anterior")));
        check(QStringLiteral("o id da obra aparece uma vez só"), list.filter(m_workId + QLatin1Char('|')).size() == 1);
        // O celular vê a lista pela API dele, com o código de pareamento.
        const QString code = jsonOfRes(QStringLiteral("admin1")).value("codigo").toString();
        m_autotestMemo.remove(QStringLiteral("res:celular"));
        QNetworkRequest request(QUrl(m_brainUrl + QStringLiteral("/v1/celular/obras")));
        request.setRawHeader("Authorization", QByteArrayLiteral("Bearer ") + code.toUtf8());
        request.setTransferTimeout(API_TIMEOUT_MS);
        QNetworkReply* reply = m_network.get(request);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            const QJsonDocument json = QJsonDocument::fromJson(reply->readAll());
            m_autotestMemo[QStringLiteral("res:celular")] = QVariantMap { { "status", reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() },
                                                                          { "json", json.object().toVariantMap() } };
        });
    } break;
    case 4: {
        if (waitFor(done(QStringLiteral("celular")), 20)) {
            return;
        }
        const QStringList list = works(jsonOfRes(QStringLiteral("celular")));
        log(QStringLiteral("C2 obras no celular:  ") + list.join(QStringLiteral("; ")));
        check(QStringLiteral("o celular lê a lista de obras com o código"), statusOf(QStringLiteral("celular")) == 200);
        check(QStringLiteral("o celular vê o nome da obra aberta no lugar do número"), list.contains(m_workId + QStringLiteral("|Sinfonia do celular")));
        setTitle(QStringLiteral("Outro título"));   // o registro acompanha o título (a conferência roda junto com a do cérebro, a cada 5 s)
    } break;
    case 5:
        if (waitFor(m_celularRegistered == m_workId + QStringLiteral("\nOutro título"), 30)) {
            return;
        }
        check(QStringLiteral("o novo título da obra foi registrado sozinho"), m_celularRegistered == m_workId + QStringLiteral("\nOutro título"), QString(m_celularRegistered).replace(QLatin1Char('\n'), QLatin1Char('|')));
        call(QStringLiteral("admin2"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 6: {
        if (waitFor(done(QStringLiteral("admin2")), 20)) {
            return;
        }
        const QStringList list = works(jsonOfRes(QStringLiteral("admin2")));
        log(QStringLiteral("C3 obras depois:      ") + list.join(QStringLiteral("; ")));
        check(QStringLiteral("o título mudou no mesmo registro (sem duplicar)"), list.contains(m_workId + QStringLiteral("|Outro título"))
                                                                              && list.filter(m_workId + QLatin1Char('|')).size() == 1);
        check(QStringLiteral("a obra anterior continua na lista"), list.contains(QStringLiteral("obra-anterior|Obra anterior")));
        refreshCelular();
    } break;
    case 7:
        // Outra janela (ou outro programa) registra a obra dela ao mesmo tempo: a lista não pode ser trocada por uma cópia velha.
        call(QStringLiteral("outra"), "PUT", QStringLiteral("/v1/celular-admin/obras/outra-janela"), QJsonObject { { "titulo", "Obra da outra janela" } });
        break;
    case 8:
        if (waitFor(done(QStringLiteral("outra")), 20)) {
            return;
        }
        check(QStringLiteral("registrar uma obra por id responde 200"), statusOf(QStringLiteral("outra")) == 200);
        setTitle(QStringLiteral("Terceiro título"));
        break;
    case 9:
        if (waitFor(m_celularRegistered == m_workId + QStringLiteral("\nTerceiro título"), 30)) {
            return;
        }
        call(QStringLiteral("admin3"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 10: {
        if (waitFor(done(QStringLiteral("admin3")), 20)) {
            return;
        }
        const QStringList list = works(jsonOfRes(QStringLiteral("admin3")));
        log(QStringLiteral("C3b obras depois:     ") + list.join(QStringLiteral("; ")));
        check(QStringLiteral("a obra da outra janela não foi apagada pelo registro da obra aberta"), list.contains(QStringLiteral("outra-janela|Obra da outra janela")));
        check(QStringLiteral("a obra anterior e a aberta (com o título novo) continuam, sem duplicar"),
              list.contains(QStringLiteral("obra-anterior|Obra anterior")) && list.contains(m_workId + QStringLiteral("|Terceiro título")) && list.size() == 3);
        // Cérebro antigo: a rota de uma obra só não existe (404). A ponte não faz nada, avisa, e nunca troca a lista inteira.
        m_celularUpsertPath = QStringLiteral("/v1/celular-admin/obras-que-nao-existem/");
        m_celularRegistered.clear();
        setTitle(QStringLiteral("Quarto título"));
        registerCelularWork();
    } break;
    case 11:
        if (waitFor(m_celularRegisterUnsupported, 20)) {
            return;
        }
        check(QStringLiteral("cérebro antigo (404): a tela avisa em português"), celularNotice().contains(QStringLiteral("versão antiga")), celularNotice());
        check(QStringLiteral("cérebro antigo: a ponte não tenta de novo sozinha"), m_celularRegisterUnsupported && !m_celularRegistering);
        call(QStringLiteral("admin4"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 12: {
        if (waitFor(done(QStringLiteral("admin4")), 20)) {
            return;
        }
        const QStringList list = works(jsonOfRes(QStringLiteral("admin4")));
        check(QStringLiteral("cérebro antigo: a lista do cérebro ficou como estava (nada foi trocado)"),
              list.size() == 3 && list.contains(m_workId + QStringLiteral("|Terceiro título")) && list.contains(QStringLiteral("outra-janela|Obra da outra janela")),
              list.join(QStringLiteral("; ")));
        m_celularUpsertPath = QStringLiteral("/v1/celular-admin/obras/");
        m_celularRegisterUnsupported = false;
        m_celularRegisterNotice.clear();
        emit celularChanged();
        // O PUT da rede de casa falha (cérebro fora do ar): a caixa tem de continuar no estado de verdade (desligada).
        const QString realUrl = m_brainUrl;
        m_brainUrl = QStringLiteral("http://127.0.0.1:9");
        m_celularStatus.clear();
        setCelularRedeLocal(true);
        m_brainUrl = realUrl;   // o pedido já saiu para o endereço de mentira
    } break;
    case 13:
        if (waitFor(!m_celularStatus.isEmpty(), 20)) {
            return;
        }
        check(QStringLiteral("PUT da rede de casa que falha: a tela diz o que houve"), m_celularStatus.contains(QStringLiteral("cérebro")), m_celularStatus);
        check(QStringLiteral("PUT da rede de casa que falha: a caixa continua desligada (a propriedade que ela mostra)"), !celularRedeLocal());
        break;
    case 14:
        if (waitFor(m_celularServerKnown, 20)) {
            return;
        }
        check(QStringLiteral("a rede de casa começa desligada"), !m_celularRede);
        setCelularRedeLocal(true);
        break;
    case 15:
        if (waitFor(m_celularRede, 20)) {
            return;
        }
        check(QStringLiteral("ligar a rede de casa vale na tela"), m_celularRede, m_celularStatus);
        call(QStringLiteral("rede1"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 16:
        if (waitFor(done(QStringLiteral("rede1")), 20)) {
            return;
        }
        check(QStringLiteral("o cérebro guardou rede_local ligada"), jsonOfRes(QStringLiteral("rede1")).value("rede_local").toBool());
        check(QStringLiteral("a tela avisa que vale na próxima abertura do servidor"), m_celularStatus.contains(QStringLiteral("próxima vez")), m_celularStatus);
        setCelularRedeLocal(false);
        break;
    case 17:
        if (waitFor(!m_celularRede, 20)) {
            return;
        }
        check(QStringLiteral("desligar a rede de casa vale na tela"), !m_celularRede);
        call(QStringLiteral("rede2"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 18:
        if (waitFor(done(QStringLiteral("rede2")), 20)) {
            return;
        }
        check(QStringLiteral("o cérebro guardou rede_local desligada"), !jsonOfRes(QStringLiteral("rede2")).value("rede_local").toBool());
        refreshCelular();
        break;
    case 19: {
        const bool expected = qEnvironmentVariableIsSet("ATELIER_AUTOTEST_CELULAR_SERVIDOR");
        if (waitFor(m_celularServerKnown && m_celularServerOn == expected, 20)) {
            return;
        }
        log(QStringLiteral("C4 servidor do celular: ") + celularServidor());
        check(expected ? QStringLiteral("o servidor do celular aberto de fora aparece como ligado")
                       : QStringLiteral("sem servidor aberto, a tela diz desligado"), m_celularServerOn == expected, celularServidor());
        if (expected && qEnvironmentVariableIsSet("ATELIER_AUTOTEST_CELULAR_PORTA")) {
            check(QStringLiteral("a porta mostrada é a que o servidor anotou ao abrir"), m_celularPort == qEnvironmentVariableIntValue("ATELIER_AUTOTEST_CELULAR_PORTA"),
                  QString::number(m_celularPort));
        }
        m_autotestMemo.remove(QStringLiteral("navegador"));
        openCelularPairing();
    } break;
    case 20: {
        const QString url = m_autotestMemo.value(QStringLiteral("navegador")).toString();
        check(QStringLiteral("Parear o celular abre a página de pareamento do cérebro"), url == m_brainUrl + QStringLiteral("/celular/parear"), url);
        finish();
    } break;
    default:
        m_autotestTimer.stop();
        break;
    }
}
