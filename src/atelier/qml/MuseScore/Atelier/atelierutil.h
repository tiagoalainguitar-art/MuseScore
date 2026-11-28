/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <algorithm>
#include <vector>

#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "draw/types/color.h"

#include "engraving/dom/chord.h"
#include "engraving/dom/chordrest.h"
#include "engraving/dom/instrument.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/part.h"
#include "engraving/dom/score.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/staff.h"

#include "notation/inotation.h"
#include "notation/inotationinteraction.h"
#include "notation/notationtypes.h"

//! Peças pequenas que a ponte do Atelier usa em mais de um arquivo (compassos do MusicXML, notas, textos do teste automático).
namespace mu::atelier::util {
using namespace mu::engraving;
using namespace mu::notation;

//! A cor das notas de uma proposta ainda não aceita.
inline const muse::draw::Color PROPOSAL_COLOR(0xC0, 0x39, 0x2B);

inline const QString SELECT_MESSAGE = QObject::tr("Selecione pelo menos um compasso com notas.");

inline const QString MANUAL_BACKUP_REASON = QStringLiteral("a pedido do compositor");   // o motivo do botão "Fazer backup agora"
inline const QString MODE_ORCHESTRATE = QStringLiteral("orquestrar");
inline const QString MODE_EDIT = QStringLiteral("editar");

//! A ordem de pautas "Orquestra" do MuseScore (share/instruments/orders.xml) e a família dos pianos.
inline const muse::String ORCHESTRAL_ORDER_ID = u"orchestra";
inline const muse::String KEYBOARDS_FAMILY_ID = u"keyboards";
inline const char* const SETTINGS_FORMATION = "atelier/formation";
inline const char* const DRUM_SET_ID = "drum_set";   // a bateria do cérebro (só a big band tem)

inline QString encoded(const QString& text)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(text));
}

inline QJsonDocument jsonOf(const QJsonObject& object)
{
    return QJsonDocument(object);
}

//! O número que o exportador de MusicXML dá a cada compasso (a mesma conta que ele faz).
//! 0 = compasso de anacruse, -1 = outro compasso irregular.
inline std::vector<int> musicXmlMeasureNumbers(const Score* score)
{
    std::vector<int> numbers;
    int measureNo = 1;
    int irregularNo = 1;
    for (const Measure* m = score->firstMeasure(); m; m = m->nextMeasure()) {
        measureNo += m->noOffset();
        if ((irregularNo + measureNo) == 2 && m->irregular()) {
            numbers.push_back(0);
        } else if (m->irregular()) {
            numbers.push_back(-1);
            ++irregularNo;
        } else {
            numbers.push_back(measureNo++);
        }
    }
    return numbers;
}

inline int indexOfNumber(const std::vector<int>& numbers, int number)
{
    for (size_t i = 0; i < numbers.size(); ++i) {
        if (numbers[i] == number) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

//! O número do compasso para mostrar: o do MusicXML, ou a posição + 1 (anacruse e compassos irregulares não têm número).
inline int informativeMeasureNumber(const std::vector<int>& numbers, int index)
{
    return numbers[index] > 0 ? numbers[index] : index + 1;
}

inline std::vector<Note*> notesOf(Segment* segment, track_idx_t firstTrack, track_idx_t lastTrackExclusive)
{
    std::vector<Note*> notes;
    for (track_idx_t track = firstTrack; track < lastTrackExclusive; ++track) {
        EngravingItem* e = segment->element(track);
        if (e && e->isChord()) {
            for (Note* n : toChord(e)->notes()) {
                notes.push_back(n);
            }
        }
    }
    return notes;
}

//! Os ids dos instrumentos das pautas, de cima para baixo (só para o teste automático).
inline QString partOrderText(const INotationPtr& notation)
{
    QStringList ids;
    for (const Part* part : notation->elements()->msScore()->parts()) {
        ids.append(part->instrument()->id().toQString());
    }
    return ids.join(QStringLiteral(", "));
}

//! Quantas notas tem cada pauta (id do instrumento=notas), só para o teste automático.
inline QString partNoteCountsText(const INotationPtr& notation)
{
    Score* score = notation->elements()->msScore();
    QStringList counts;
    for (const Part* part : score->parts()) {
        int notes = 0;
        for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
            notes += static_cast<int>(notesOf(s, staff2track(part->staves().front()->idx()),
                                              staff2track(part->staves().back()->idx() + 1)).size());
        }
        counts.append(part->instrument()->id().toQString() + QLatin1Char('=') + QString::number(notes));
    }
    return counts.join(QStringLiteral(", "));
}

//! Nome longo e abreviado de cada pauta (só para o teste automático).
inline QString partNamesText(const INotationPtr& notation)
{
    QStringList names;
    for (const Part* part : notation->elements()->msScore()->parts()) {
        names.append(part->instrument()->id().toQString() + QStringLiteral("{") + part->instrument()->nameAsPlainText().toQString()
                     + QStringLiteral("|") + part->instrument()->abbreviatureAsPlainText().toQString() + QStringLiteral("}"));
    }
    return names.join(QStringLiteral(", "));
}

//! Por pauta: vozes com notas e o maior acorde (só para o teste automático).
inline QString partShapeText(const INotationPtr& notation)
{
    Score* score = notation->elements()->msScore();
    QStringList shapes;
    for (const Part* part : score->parts()) {
        int voices = 0;
        size_t biggestChord = 0;
        for (track_idx_t track = staff2track(part->staves().front()->idx());
             track < staff2track(part->staves().back()->idx() + 1); ++track) {
            bool used = false;
            for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
                EngravingItem* e = s->element(track);
                if (e && e->isChord()) {
                    used = true;
                    biggestChord = std::max(biggestChord, toChord(e)->notes().size());
                }
            }
            voices += used ? 1 : 0;
        }
        shapes.append(part->instrument()->id().toQString() + QStringLiteral("(vozes=") + QString::number(voices)
                      + QStringLiteral(",maiorAcorde=") + QString::number(biggestChord) + QStringLiteral(")"));
    }
    return shapes.join(QStringLiteral(", "));
}

//! Seleciona os compassos de uma posição a outra numa pauta só (como o compositor faria com o mouse). Só para o teste automático.
inline void selectStaffMeasures(const INotationPtr& notation, staff_idx_t staff, int firstIdx, int lastIdx)
{
    Score* score = notation->elements()->msScore();
    Measure* first = score->crMeasure(firstIdx);
    Measure* last = score->crMeasure(lastIdx);
    if (!first || !last || staff >= score->nstaves()) {
        return;
    }
    ChordRest* a = nullptr;
    ChordRest* b = nullptr;
    for (Segment* s = first->first(SegmentType::ChordRest); s && !a; s = s->next(SegmentType::ChordRest)) {
        EngravingItem* e = s->element(staff2track(staff));
        a = e && e->isChordRest() ? toChordRest(e) : nullptr;
    }
    for (Segment* s = last->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
        EngravingItem* e = s->element(staff2track(staff));
        b = e && e->isChordRest() ? toChordRest(e) : b;
    }
    if (a && b) {
        notation->interaction()->select({ a }, SelectType::SINGLE, staff);
        notation->interaction()->select({ b }, SelectType::RANGE, staff);
    }
}

//! Seleciona os compassos de uma posição a outra, em todas as pautas (como o compositor faria com o mouse).
inline void selectMeasures(const INotationPtr& notation, int firstIdx, int lastIdx)
{
    Score* score = notation->elements()->msScore();
    Measure* first = score->crMeasure(firstIdx);
    Measure* last = score->crMeasure(lastIdx);
    if (!first || !last) {
        return;
    }
    const staff_idx_t lastStaff = score->nstaves() - 1;
    EngravingItem* a = first->first(SegmentType::ChordRest) ? first->first(SegmentType::ChordRest)->element(staff2track(0)) : nullptr;
    EngravingItem* b = last->first(SegmentType::ChordRest) ? last->first(SegmentType::ChordRest)->element(staff2track(lastStaff)) : nullptr;
    if (a && b && a->isChordRest() && b->isChordRest()) {
        notation->interaction()->select({ toChordRest(a) }, SelectType::SINGLE, 0);
        notation->interaction()->select({ toChordRest(b) }, SelectType::RANGE, lastStaff);
    }
}
}
