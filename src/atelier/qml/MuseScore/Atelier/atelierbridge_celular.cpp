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

//! A obra aberta, com o `atelierId`, entra na lista de obras do celular (PUT /v1/celular-admin/obras). O cérebro SUBSTITUI a
//! lista inteira, então primeiro se lê a lista de agora (GET /v1/celular-admin/pareamento, campo "obras"), troca-se ou
//! acrescenta-se esta obra e a lista toda é gravada: as outras obras já registradas não se perdem.
void AtelierBridge::registerCelularWork()
{
    if (m_workId.isEmpty() || !m_connected) {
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
    const auto finish = [this]() {
        m_celularRegistering = false;
        if (m_celularRegisterAgain) {
            m_celularRegisterAgain = false;
            registerCelularWork();
        }
    };
    callApi("GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonDocument(), [this, work, title, key, finish](int status, const QJsonDocument& json) {
        if (status != 200) {
            if (status != 0) {
                m_celularNotice = apiError(status, json);
                emit celularChanged();
            }
            finish();
            return;
        }
        QJsonArray works;
        bool replaced = false;
        for (const QJsonValue& value : json.object().value(QStringLiteral("obras")).toArray()) {
            QJsonObject existing = value.toObject();
            if (existing.value(QStringLiteral("id")).toString() == work) {
                existing.insert(QStringLiteral("titulo"), title);
                replaced = true;
            }
            works.append(existing);
        }
        if (!replaced) {
            works.append(QJsonObject { { "id", work }, { "titulo", title } });
        }
        while (works.size() > MAX_REGISTERED_WORKS) {
            works.removeFirst();
        }
        callApi("PUT", QStringLiteral("/v1/celular-admin/obras"), jsonOf(QJsonObject { { "obras", works } }),
                [this, key, title, finish](int putStatus, const QJsonDocument& putJson) {
            if (putStatus == 200) {
                m_celularRegistered = key;
                m_celularRegisteredTitle = title;
                m_celularNotice.clear();
            } else if (putStatus != 0) {
                m_celularNotice = apiError(putStatus, putJson);
            }
            emit celularChanged();
            finish();
        });
    });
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
        if (waitFor(m_celularServerKnown, 20)) {
            return;
        }
        check(QStringLiteral("a rede de casa começa desligada"), !m_celularRede);
        setCelularRedeLocal(true);
        break;
    case 8:
        if (waitFor(m_celularRede, 20)) {
            return;
        }
        check(QStringLiteral("ligar a rede de casa vale na tela"), m_celularRede, m_celularStatus);
        call(QStringLiteral("rede1"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 9:
        if (waitFor(done(QStringLiteral("rede1")), 20)) {
            return;
        }
        check(QStringLiteral("o cérebro guardou rede_local ligada"), jsonOfRes(QStringLiteral("rede1")).value("rede_local").toBool());
        check(QStringLiteral("a tela avisa que vale na próxima abertura do servidor"), m_celularStatus.contains(QStringLiteral("próxima vez")), m_celularStatus);
        setCelularRedeLocal(false);
        break;
    case 10:
        if (waitFor(!m_celularRede, 20)) {
            return;
        }
        check(QStringLiteral("desligar a rede de casa vale na tela"), !m_celularRede);
        call(QStringLiteral("rede2"), "GET", QStringLiteral("/v1/celular-admin/pareamento"), QJsonObject());
        break;
    case 11:
        if (waitFor(done(QStringLiteral("rede2")), 20)) {
            return;
        }
        check(QStringLiteral("o cérebro guardou rede_local desligada"), !jsonOfRes(QStringLiteral("rede2")).value("rede_local").toBool());
        refreshCelular();
        break;
    case 12: {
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
    case 13: {
        const QString url = m_autotestMemo.value(QStringLiteral("navegador")).toString();
        check(QStringLiteral("Parear o celular abre a página de pareamento do cérebro"), url == m_brainUrl + QStringLiteral("/celular/parear"), url);
        finish();
    } break;
    default:
        m_autotestTimer.stop();
        break;
    }
}
