/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Ditado (o modelo do Whisper, baixado só quando o compositor aperta o botão, e o idioma), a formação pronta de big band,
 * a partitura nova de big band (o cérebro grava o arquivo e o MuseScore o abre), vários arquivos de uma vez e a área de
 * transferência. A transcrição em si é uma ferramenta comum (callTool em /v1/dictation/transcribe).
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <QClipboard>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::notation;

namespace {
const char* const DICTATION_STATE_PATH = "/v1/dictation/state";
// A partitura nova de big band que este Atelier pediu ao cérebro. Vai no ambiente porque, com outra obra aberta, o MuseScore
// abre o arquivo numa janela nova (outro processo, que herda o ambiente): o painel de lá reconhece o arquivo pelo caminho.
const char* const NEW_BIGBAND_ENV = "ATELIER_BIGBAND_NOVA";

QString normalizedPath(const QString& path)
{
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
}
}

// ------------------------------------------------------------------ arquivos e área de transferência

QStringList AtelierBridge::chooseFiles(const QString& title, const QStringList& filters)
{
    std::vector<std::string> filter;
    for (const QString& f : filters) {
        filter.push_back(f.toStdString());
    }
    QStringList list;
    for (const muse::io::path_t& path : interactive()->selectOpeningFilesSync(title.toStdString(), muse::io::path_t(), filter)) {
        list.append(path.toQString());
    }
    return list;
}

void AtelierBridge::copyToClipboard(const QString& text)
{
    if (QClipboard* clipboard = QGuiApplication::clipboard()) {
        clipboard->setText(text);
    }
}

void AtelierBridge::autotestSelectStaff(int staff, int firstIdx, int lastIdx)
{
    INotationPtr notation = globalContext()->currentNotation();
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && notation && staff >= 0) {
        selectStaffMeasures(notation, static_cast<mu::engraving::staff_idx_t>(staff), firstIdx, lastIdx);
    }
}

// ------------------------------------------------------------------ ditado

void AtelierBridge::setDictation(const QVariantMap& state)
{
    if (state == m_dictation) {
        return;
    }
    m_dictation = state;
    emit dictationChanged();
}

void AtelierBridge::refreshDictation()
{
    callApi("GET", QString::fromLatin1(DICTATION_STATE_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            return;   // cérebro desligado ou antigo: a tela continua como estava (o botão de ditar só liga com "instalado")
        }
        setDictation(json.object().toVariantMap());
        if (m_dictation.value("baixando").toBool() && !m_dictationTimer.isActive()) {
            m_dictationTimer.start(1000);   // um download que já estava em andamento (outra janela, por exemplo)
        }
    });
}

void AtelierBridge::pollDictation()
{
    if (m_dictationPollPending) {   // uma consulta de cada vez
        return;
    }
    m_dictationPollPending = true;
    callApi("GET", QString::fromLatin1(DICTATION_STATE_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_dictationPollPending = false;
        if (status != 200) {
            // tenta de novo no próximo tique; depois de muitas falhas seguidas, para de esperar e avisa
            if (++m_dictationFailures >= MAX_JOB_FAILURES) {
                m_dictationFailures = 0;
                m_dictationTimer.stop();
                QVariantMap state = m_dictation;
                state["baixando"] = false;
                setDictation(state);
                finishTool(QStringLiteral("dictationDownload"), false, QVariant(),
                           tr("Parei de acompanhar o download do ditado: o cérebro não responde. Feche tudo, abra de novo pelo atalho e toque em Baixar o ditado (o que já veio fica guardado)."));
            }
            return;
        }
        m_dictationFailures = 0;
        setDictation(json.object().toVariantMap());
        if (!m_dictation.value("baixando").toBool()) {
            m_dictationTimer.stop();
            const bool installed = m_dictation.value("instalado").toBool();
            finishTool(QStringLiteral("dictationDownload"), installed, QVariant(m_dictation),
                       installed ? tr("O ditado está pronto.") : m_dictation.value("mensagem").toString());
        }
    });
}

void AtelierBridge::downloadDictation()
{
    callApi("POST", QStringLiteral("/v1/dictation/download"), jsonOf(QJsonObject()), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            finishTool(QStringLiteral("dictationDownload"), false, QVariant(), apiError(status, json));
            return;
        }
        setDictation(json.object().toVariantMap());
        if (m_dictation.value("instalado").toBool()) {
            finishTool(QStringLiteral("dictationDownload"), true, QVariant(m_dictation), tr("O ditado está pronto."));
            return;
        }
        if (!m_dictationTimer.isActive()) {
            m_dictationFailures = 0;
            m_dictationTimer.start(1000);
        }
    });
}

void AtelierBridge::cancelDictationDownload()
{
    callApi("POST", QStringLiteral("/v1/dictation/download/cancel"), jsonOf(QJsonObject()), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            finishTool(QStringLiteral("dictationDownload"), false, QVariant(), apiError(status, json));
            return;
        }
        setDictation(json.object().toVariantMap());
        pollDictation();   // o cérebro para no próximo pedaço: o relógio continua até ele dizer que parou
    });
}

void AtelierBridge::setDictationLanguage(const QString& language)
{
    callApi("PUT", QStringLiteral("/v1/dictation/language"), jsonOf({ { "idioma", language } }), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            finishTool(QStringLiteral("dictationLanguage"), false, QVariant(), apiError(status, json));
            return;
        }
        QVariantMap state = m_dictation;
        state["idioma"] = json.object().value(QStringLiteral("idioma")).toString();
        setDictation(state);
        finishTool(QStringLiteral("dictationLanguage"), true, QVariant(state), QString());
    });
}

// ------------------------------------------------------------------ big band

QString AtelierBridge::bigbandFormationName() const
{
    const QString base = tr("Big band");
    QStringList names;
    for (const QVariant& v : m_savedFormations) {
        names.append(v.toMap().value("name").toString());
    }
    QString name = base;
    for (int n = 2; names.contains(name); ++n) {
        name = QStringLiteral("%1 (%2)").arg(base).arg(n);
    }
    return name;
}

void AtelierBridge::useBigbandFormation()
{
    // A tela já pediu confirmação ("a formação de agora será trocada"); uma formação guardada nunca é sobrescrita.
    const QString name = bigbandFormationName();
    callApi("POST", QStringLiteral("/v1/bigband/formacao_padrao/salvar"), jsonOf({ { "nome", name } }),
            [this, name](int status, const QJsonDocument& json) {
        if (status != 200) {
            setFormationNotice(apiError(status, json));
            finishTool(QStringLiteral("bbFormation"), false, QVariant(), apiError(status, json));
            return;
        }
        setFormation(json.object().value(QStringLiteral("itens")).toArray().toVariantList());
        loadSavedFormations();
        const QString message = tr("Formação de big band escolhida (e guardada como “%1”).").arg(json.object().value(QStringLiteral("nome")).toString(name));
        setFormationNotice(message);
        finishTool(QStringLiteral("bbFormation"), true, QVariant(json.object().toVariantMap()), message);
    });
}

void AtelierBridge::newBigbandScore(const QVariantMap& body)
{
    if (workBusy()) {
        finishTool(QStringLiteral("bbNew"), false, QVariant(), tr("Já há uma ação em andamento. Espere terminar ou toque em Cancelar."));
        return;
    }
    setToolBusy(true, tr("Criando a partitura de big band"));   // dois toques não criam duas partituras
    callApi("POST", QStringLiteral("/v1/bigband/partitura_nova"), QJsonDocument(QJsonObject::fromVariantMap(body)),
            [this](int status, const QJsonDocument& json) {
        setToolBusy(false);
        if (status != 200) {
            finishTool(QStringLiteral("bbNew"), false, QVariant(), apiError(status, json));
            return;
        }
        QVariantMap result = json.object().toVariantMap();
        result.remove(QStringLiteral("musicxml"));   // a tela não precisa do texto do arquivo
        const QString path = QDir::fromNativeSeparators(json.object().value(QStringLiteral("caminho")).toString());
        const QString name = QFileInfo(path).fileName();
        qputenv(NEW_BIGBAND_ENV, normalizedPath(path).toUtf8());
        const bool verify = qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String("bigband");
        if (verify) {
            qputenv("ATELIER_AUTOTEST_MODE", "bigbandverify");   // a outra janela herda o ambiente: só confere a partitura nova
        }
        const muse::Ret ret = projectFiles()->openProject(project::ProjectFile(muse::io::path_t(path)));
        if (verify) {
            qputenv("ATELIER_AUTOTEST_MODE", "bigband");   // a janela nova já nasceu; esta continua o próprio roteiro
        }
        if (!ret) {
            finishTool(QStringLiteral("bbNew"), false, QVariant(result),
                       tr("A partitura nova foi criada (%1), mas não consegui abri-la. Abra-a pelo menu Arquivo: %2").arg(name, QDir::toNativeSeparators(path)));
            return;
        }
        finishTool(QStringLiteral("bbNew"), true, QVariant(result),
                   tr("Partitura nova de big band aberta: %1. Salve-a com Arquivo > Salvar como, num lugar seu.").arg(name));
    });
}

void AtelierBridge::claimNewBigbandScore()
{
    const QString wanted = qEnvironmentVariable(NEW_BIGBAND_ENV);
    project::INotationProjectPtr project = globalContext()->currentProject();
    if (wanted.isEmpty() || !project || m_workId.isEmpty() || m_profile == QLatin1String("bigband")) {
        return;
    }
    if (normalizedPath(project->path().toQString()) != wanted) {
        return;
    }
    // Uma vez só: abrir o mesmo arquivo de novo depois não muda o tipo que o compositor escolheu. A variável sai quando o
    // cérebro gravou o tipo (setProfile); se falhar, a próxima vez que a obra for lida tenta de novo.
    if (m_claimingBigband) {
        return;
    }
    m_claimingBigband = true;
    setProfile(QStringLiteral("bigband"));
}
