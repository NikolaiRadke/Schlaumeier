#!/usr/bin/env node
/*
 * Bringt modelle.json auf den neuesten Stand. Laeuft jede Woche als GitHub-Action
 * (.github/workflows/modelle.yml); jeder Schlaumeier holt sich die Datei einmal am Tag.
 *
 * Quelle ist die oeffentliche Modell-Liste von LiteLLM, dort stehen Preise und
 * Abschalttermine aller drei Anbieter. API-Keys braucht es dafuer nicht.
 *
 * - Preise der benutzten Modelle uebernehmen
 * - Wird ein Modell bald abgeschaltet: auf den neuesten Nachfolger derselben Klasse
 *   wechseln, der hoechstens doppelt so viel kostet
 * - Gibt es bis eine Woche vor der Abschaltung keinen: den guenstigsten nehmen, auch wenn er
 *   bis zu fuenfmal so viel kostet. Sonst waere der Schlaumeier stumm.
 * - Alles andere Unklare bleibt, wie es ist, steht als Hinweis im Bericht und wird in der
 *   naechsten Woche wieder geprueft. Kein Mensch muss etwas bestaetigen.
 *
 * Aufruf: node .github/scripts/update-models.js [LiteLLM-Datei]
 */

"use strict";

const fs = require('fs');
const path = require('path');

const LIST_FILE = path.join(__dirname, '..', '..', 'modelle.json');
const SOURCE_URL = 'https://raw.githubusercontent.com/BerriAI/litellm/main/model_prices_and_context_window.json';
const SWITCH_DAYS = 45;       // so lange vor der Abschaltung wird gewechselt
const ALIVE_DAYS = 30;        // spaetestens dann ein neues Datum: ohne Commits schaltet GitHub die Action nach 60 Tagen ab
const MAX_PRICE_FACTOR = 2;   // teurer darf ein Nachfolger normalerweise nicht sein
const LAST_DAYS = 10;         // so kurz vor dem Ende (der letzte oder vorletzte Lauf) darf er mehr kosten ...
const LAST_PRICE_FACTOR = 5;  // ... aber hoechstens so viel
const MAX_PRICE_JUMP = 5;     // groessere Spruenge beim selben Modell sind eher Tippfehler
const DAY_MS = 24 * 3600 * 1000;

// Welche Modelle koennen eine Aufgabe uebernehmen, ohne dass sich die Firmware aendert?
// Die Gruppe im Muster ist die Versionsnummer, danach wird sortiert. Die alten Namen mit
// Datum (voxtral-mini-tts-2603) passen absichtlich nicht.
const ROLES = {
    openai_sprache: { prefix: '', mode: 'realtime', pattern: /^gpt-realtime-(\d+(?:\.\d+)?)-mini$/ },
    openai_abschrift: { prefix: '', mode: 'audio_transcription', pattern: /^gpt-(?:(\d+(?:\.\d+)?)-)?transcribe$/ },
    openai_suche: { prefix: '', mode: 'chat', pattern: /^gpt-(\d+(?:\.\d+)?)-luna$/ },
    // Bis Dezember 2026 hiessen sie gemini-4-live, seitdem gemini-live-1
    gemini_sprache: { prefix: 'gemini/', mode: 'realtime', pattern: /^gemini-live-(\d+(?:\.\d+)?)$/ },
    mistral_text: { prefix: 'mistral/', mode: 'chat', pattern: /^mistral-small-(\d{4}|\d{1,2}(?:-\d+)?)$/ },
    mistral_abschrift: { prefix: 'mistral/', mode: 'audio_transcription', pattern: /^voxtral-mini-transcribe-(\d{1,2}(?:-\d+)?)$/ },
    mistral_stimme: { prefix: 'mistral/', mode: 'audio_speech', pattern: /^voxtral-mini-tts-(\d{1,2}(?:-\d+)?)$/ }
};

// Preis in modelle.json: Feld bei LiteLLM und Umrechnung
const PRICES = {
    ton_rein: ['input_cost_per_audio_token', 1e6],
    ton_cache: ['cache_read_input_audio_token_cost', 1e6],
    ton_raus: ['output_cost_per_audio_token', 1e6],
    text_rein: ['input_cost_per_token', 1e6],
    text_cache: ['cache_read_input_token_cost', 1e6],
    text_raus: ['output_cost_per_token', 1e6],
    je_suche: ['search_context_cost_per_query', 1],
    je_minute: ['input_cost_per_second', 60],
    je_mio_zeichen: ['input_cost_per_character', 1e6]
};

/** Preis aus einem LiteLLM-Eintrag, undefined wenn er fehlt */
function sourcePrice(model, key) {
    const [field, factor] = PRICES[key];
    const raw = key === 'je_suche' ? model[field]?.search_context_size_medium : model[field];
    return typeof raw === 'number' && raw >= 0 ? Number((raw * factor).toPrecision(4)) : undefined;
}

/** Tage bis zur Abschaltung, Infinity ohne Termin */
function daysLeft(model, today) {
    const date = Date.parse(model.deprecation_date);
    return Number.isNaN(date) ? Infinity : (date - Date.parse(today)) / DAY_MS;
}

function compareVersions(a, b) {
    const pa = a.split(/[.-]/).map(Number);
    const pb = b.split(/[.-]/).map(Number);
    for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
        const diff = (pa[i] || 0) - (pb[i] || 0);
        if (diff) return diff;
    }
    return 0;
}

/** Modelle derselben Klasse, die noch lange genug laufen, das neueste zuerst */
function findSuccessors(role, current, source, today) {
    const { prefix, mode, pattern } = ROLES[role];
    const oldest = current.match(pattern)?.[1] || '0';   // nie zurueck auf eine aeltere Version
    const found = [];
    for (const [id, model] of Object.entries(source)) {
        if (!id.startsWith(prefix) || model?.mode !== mode) continue;
        const name = id.slice(prefix.length);
        const match = name.match(pattern);
        if (!match || name === current || daysLeft(model, today) <= SWITCH_DAYS) continue;
        const version = match[1] || '0';
        if (compareVersions(version, oldest) >= 0) found.push({ name, model, version });
    }
    // Bei gleicher Version (3 und 3-0) der kuerzere Name: der wandert bei Korrekturen mit
    found.sort((a, b) => compareVersions(b.version, a.version) || a.name.length - b.name.length);
    return found;
}

// Darf beim Nachfolger fehlen (OpenAI rechnet manche Abschriften nach Tokens ab): Lieber fehlt der kleine Betrag
// in der Kostenanzeige, als dass der Schlaumeier verstummt
const OPTIONAL = { openai_abschrift: ['je_minute'] };

/** Um wie viel teurer ist der Nachfolger? Zaehlt der Preis, der am meisten steigt; undefined wenn einer fehlt */
function priceFactor(entry, model, keys) {
    let factor = 0;
    for (const key of keys) {
        const price = sourcePrice(model, key);
        if (price === undefined) return undefined;
        factor = Math.max(factor, entry[key] > 0 ? price / entry[key] : price > 0 ? Infinity : 0);
    }
    return factor;
}

/** Einen Eintrag pruefen. Gibt den neuen Eintrag zurueck, Meldungen kommen in log und problems */
function updateEntry(role, entry, source, today, log, problems) {
    const { prefix } = ROLES[role];
    const model = source[prefix + entry.modell];
    if (!model) {
        problems.push(`${role}: ${entry.modell} steht nicht mehr in der Quelle`);
        return entry;
    }
    const keys = Object.keys(PRICES).filter(key => key in entry);
    const left = daysLeft(model, today);

    if (left <= SWITCH_DAYS) {
        const all = findSuccessors(role, entry.modell, source, today)
            .map(next => ({ ...next, factor: priceFactor(entry, next.model, keys.filter(key =>
                !OPTIONAL[role]?.includes(key) || sourcePrice(next.model, key) !== undefined)) }));
        let next = all.find(n => n.factor <= MAX_PRICE_FACTOR);
        if (!next && left <= LAST_DAYS)
            next = all.filter(n => n.factor <= LAST_PRICE_FACTOR).sort((a, b) => a.factor - b.factor)[0];
        if (!next) {
            const seen = all.map(n => `${n.name} (${n.factor === undefined ? 'Preis fehlt' : n.factor.toFixed(1) + '-facher Preis'})`).join(', ');
            problems.push(`${role}: ${entry.modell} endet am ${model.deprecation_date}, kein passender Nachfolger${seen && ': ' + seen}`);
            return entry;
        }
        const result = { ...entry, modell: next.name };
        for (const key of keys) result[key] = sourcePrice(next.model, key);
        log.push(`${role}: ${next.name} statt ${entry.modell} (endet am ${model.deprecation_date})`);
        return result;
    }

    if (left < Infinity) log.push(`${role}: ${entry.modell} endet am ${model.deprecation_date}, noch ${Math.floor(left)} Tage`);
    const result = { ...entry };
    for (const key of keys) {
        const price = sourcePrice(model, key);
        if (price === undefined || price === entry[key]) continue;
        if (price > entry[key] * MAX_PRICE_JUMP || price < entry[key] / MAX_PRICE_JUMP) {
            problems.push(`${role}: ${entry.modell}: ${key} ${price} statt ${entry[key]} sieht falsch aus`);
            continue;
        }
        log.push(`${role}: ${entry.modell}: ${key} ${price} statt ${entry[key]}`);
        result[key] = price;
    }
    return result;
}

/**
 * Ganze Liste aktualisieren
 * @returns {{list: Object, changed: boolean, log: string[], problems: string[]}}
 */
function update(list, source, today) {
    const log = [];
    const problems = [];
    const modelle = {};
    for (const [role, entries] of Object.entries(list.modelle)) {
        modelle[role] = ROLES[role]
            ? entries.map(entry => updateEntry(role, entry, source, today, log, problems))
            : entries;
    }
    const changed = JSON.stringify(modelle) !== JSON.stringify(list.modelle);
    const old = (Date.parse(today) - Date.parse(list.stand)) / DAY_MS >= ALIVE_DAYS;
    return { list: { ...list, stand: changed || old ? today : list.stand, modelle }, changed: changed || old, log, problems };
}

/** Eine Zeile je Modell, damit Aenderungen auf GitHub gut zu lesen sind */
function format(list) {
    const entry = e => '      {' + Object.entries(e).map(([k, v]) => `${JSON.stringify(k)}: ${JSON.stringify(v)}`).join(', ') + '}';
    const roles = Object.entries(list.modelle).map(([role, entries]) =>
        `    ${JSON.stringify(role)}: [\n${entries.map(entry).join(',\n')}\n    ]`);
    return `{\n  "format": ${list.format},\n  "stand": ${JSON.stringify(list.stand)},\n  "modelle": {\n${roles.join(',\n')}\n  }\n}\n`;
}

/** Quelle laden, bei einer Stoerung mehrmals versuchen */
async function download() {
    for (let i = 1; ; i++) {
        try {
            const response = await fetch(SOURCE_URL, { signal: AbortSignal.timeout(60000) });
            if (!response.ok) throw new Error(`HTTP ${response.status}`);
            return await response.json();
        } catch (error) {
            if (i === 3) throw new Error(`Quelle nicht erreichbar (${error.message}), naechster Versuch in einer Woche`);
            await new Promise(resolve => setTimeout(resolve, i * 20000));
        }
    }
}

async function main() {
    const file = process.argv[2];
    let source;
    if (file) {
        source = JSON.parse(fs.readFileSync(file, 'utf8'));
    } else {
        source = await download();
    }
    const list = JSON.parse(fs.readFileSync(LIST_FILE, 'utf8'));
    const result = update(list, source, new Date().toISOString().slice(0, 10));
    if (result.changed) fs.writeFileSync(LIST_FILE, format(result.list));
    result.log.forEach(line => console.log(`- ${line}`));
    if (!result.log.length && !result.problems.length) console.log('- Alles aktuell');
    // Nur ein Hinweis im Bericht, kein Fehler: sonst schickt GitHub eine Mail
    result.problems.forEach(line => console.log(`::warning::${line}`));
}

if (require.main === module) main().catch(error => console.log(`::warning::${error.message}`));

module.exports = { update, format, ROLES };
