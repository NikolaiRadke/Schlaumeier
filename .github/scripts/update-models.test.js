"use strict";

// Aufruf: node --test .github/scripts/update-models.test.js
const test = require('node:test');
const assert = require('node:assert');
const fs = require('fs');
const path = require('path');
const { update, format, ROLES } = require('./update-models');

const TODAY = '2026-12-24';
const voice = (extra = {}) => ({
    mode: 'realtime', input_cost_per_audio_token: 1e-5, cache_read_input_audio_token_cost: 3e-7, output_cost_per_audio_token: 2e-5,
    input_cost_per_token: 6e-7, cache_read_input_token_cost: 6e-8, output_cost_per_token: 2.4e-6, ...extra
});
const list = () => ({
    format: 1, stand: TODAY,
    modelle: { openai_sprache: [{ modell: 'gpt-realtime-2.1-mini', ton_rein: 10, ton_cache: 0.3, ton_raus: 20, text_rein: 0.6, text_cache: 0.06, text_raus: 2.4 }] }
});
const run = (source, l = list(), today = TODAY) => update(l, source, today);
const first = result => result.list.modelle.openai_sprache[0];

test('nichts zu tun: keine Aenderung', () => {
    const r = run({ 'gpt-realtime-2.1-mini': voice(), 'gpt-realtime-3-mini': voice() });
    assert.equal(r.changed, false);
    assert.deepEqual(r.problems, []);
});

test('Abschaltung in Sicht: neuester Nachfolger derselben Klasse', () => {
    const r = run({
        'gpt-realtime-2.1-mini': voice({ deprecation_date: '2027-01-20' }),
        'gpt-realtime-2.9-mini': voice(), 'gpt-realtime-2.10-mini': voice({ output_cost_per_audio_token: 3e-5 }),
        'gpt-realtime-9': voice(), 'gpt-realtime-translate': voice(), 'gpt-realtime-8-mini': voice({ deprecation_date: '2027-01-01' })
    });
    // Versionen zaehlen wie 2.9 < 2.10
    assert.equal(first(r).modell, 'gpt-realtime-2.10-mini');
    assert.equal(first(r).ton_raus, 30);
    assert.equal(r.changed, true);
    assert.deepEqual(r.problems, []);
});

test('Abschaltung noch weit weg: bleibt', () => {
    const r = run({ 'gpt-realtime-2.1-mini': voice({ deprecation_date: '2027-06-01' }), 'gpt-realtime-3-mini': voice() });
    assert.equal(r.changed, false);
    assert.equal(r.log.length, 1);
});

test('zu teurer, preisloser, fehlender Nachfolger oder unbekanntes Modell: bleibt', () => {
    const dying = voice({ deprecation_date: '2027-01-20' });
    for (const source of [
        { 'gpt-realtime-2.1-mini': dying, 'gpt-realtime-3-mini': voice({ output_cost_per_audio_token: 5e-5 }) },
        { 'gpt-realtime-2.1-mini': dying, 'gpt-realtime-3-mini': { mode: 'realtime' } },
        { 'gpt-realtime-2.1-mini': dying },
        {}
    ]) {
        const r = run(source);
        assert.equal(r.changed, false);
        assert.equal(r.problems.length, 1);
    }
});

test('neuester zu teuer: der naechste, der passt', () => {
    const r = run({
        'gpt-realtime-2.1-mini': voice({ deprecation_date: '2027-01-20' }),
        'gpt-realtime-3-mini': voice(), 'gpt-realtime-4-mini': voice({ output_cost_per_audio_token: 9e-5 })
    });
    assert.equal(first(r).modell, 'gpt-realtime-3-mini');
});

test('kurz vor der Abschaltung: der guenstigste, hoechstens fuenfmal so teuer', () => {
    const dying = voice({ deprecation_date: '2027-01-02' });
    const r = run({
        'gpt-realtime-2.1-mini': dying,
        'gpt-realtime-3-mini': voice({ output_cost_per_audio_token: 5e-5 }),
        'gpt-realtime-4-mini': voice({ output_cost_per_audio_token: 9e-5 }), 'gpt-realtime-5-mini': { mode: 'realtime' }
    });
    assert.equal(first(r).modell, 'gpt-realtime-3-mini');
    assert.equal(first(r).ton_raus, 50);
    assert.deepEqual(r.problems, []);
    const tooMuch = run({ 'gpt-realtime-2.1-mini': dying, 'gpt-realtime-3-mini': voice({ output_cost_per_audio_token: 2e-4 }) });
    assert.equal(tooMuch.changed, false);
    assert.equal(tooMuch.problems.length, 1);
});

test('Abschrift: auch ein Nachfolger ohne Minutenpreis', () => {
    const l = { format: 1, stand: '2026-12-24', modelle: { openai_abschrift: [{ modell: 'gpt-transcribe', je_minute: 0.0045 }] } };
    const r = run({
        'gpt-transcribe': { mode: 'audio_transcription', input_cost_per_second: 7.5e-5, deprecation_date: '2027-01-02' },
        'gpt-2-transcribe': { mode: 'audio_transcription', input_cost_per_token: 1e-6 }
    }, l);
    assert.deepEqual(JSON.parse(JSON.stringify(r.list.modelle.openai_abschrift)), [{ modell: 'gpt-2-transcribe' }]);
    assert.deepEqual(r.problems, []);
});

test('nie zurueck auf eine aeltere Version', () => {
    const r = run({ 'gpt-realtime-2.1-mini': voice({ deprecation_date: '2027-01-20' }), 'gpt-realtime-2-mini': voice() });
    assert.equal(r.changed, false);
    assert.equal(r.problems.length, 1);
});

test('Preise: normale Aenderung ja, Tippfehler nein', () => {
    const r = run({ 'gpt-realtime-2.1-mini': voice({ input_cost_per_audio_token: 8e-6, output_cost_per_audio_token: 2e-2 }) });
    assert.equal(first(r).ton_rein, 8);
    assert.equal(first(r).ton_raus, 20);
    assert.equal(r.problems.length, 1);
});

test('nach 30 Tagen neues Datum, sonst nicht', () => {
    const source = { 'gpt-realtime-2.1-mini': voice() };
    assert.equal(run(source, list(), '2027-01-22').changed, false);
    assert.equal(run(source, list(), '2027-01-23').list.stand, '2027-01-23');
});

test('modelle.json: Format und Aufgaben stimmen', () => {
    const text = fs.readFileSync(path.join(__dirname, '..', '..', 'modelle.json'), 'utf8');
    const real = JSON.parse(text);
    assert.equal(format(real), text);
    assert.equal(real.format, 1);
    assert.match(real.stand, /^\d{4}-\d\d-\d\d$/);
    assert.ok(text.length < 16 * 1024);
    assert.deepEqual(Object.keys(real.modelle).sort(), Object.keys(ROLES).sort());
    for (const entries of Object.values(real.modelle)) {
        for (const e of entries) assert.match(e.modell, /^[A-Za-z0-9._-]{1,47}$/);
        // Der letzte Eintrag gilt fuer jede Firmware
        assert.ok(entries.length && !('ab_firmware' in entries.at(-1)));
    }
});
