"""Setzt aus der Vorlage anleitung.html und texte/<sprache>.txt die Anleitung je Sprache zusammen.

Textdatei: je Zeile "schluessel = Text", Zeilen mit # sind Kommentare.
**fett**, [[was man sagt]], {wake} ist das Wake Word, "Titel :: Text" trennt Titel und Rest.
Fehlt ein Schluessel oder ist einer zu viel, bricht das Programm ab.
"""
import pathlib, re

SPRACHEN = {'de': 'Schlaumeier', 'en': 'Hi ESP', 'es': 'Hi ESP', 'fr': 'Hi ESP', 'it': 'Hi ESP'}

def laden(lang):
    werte = {}
    for zeile in pathlib.Path(f'texte/{lang}.txt').read_text('utf-8').splitlines():
        if zeile.strip() and not zeile.startswith('#'):
            k, _, v = zeile.partition(' = ')
            assert v and k not in werte, f'{lang}: {zeile[:60]}'
            werte[k] = v.strip()
    return werte

def html(key, text, lang, wake):
    text = text.replace('{wake}', wake)
    if lang == 'fr':        # geschuetzte Leerzeichen, sonst stehen « und ? allein am Zeilenende
        text = re.sub(r'« ', '«\u00a0', re.sub(r' (?=[»?!;]|:(?!:))', '\u00a0', text))
    text = re.sub(r'\*\*(.+?)\*\*', r'<b>\1</b>', text)
    text = re.sub(r'\[\[(.+?)\]\]', r'<span class="say">\1</span>', text)
    if ' :: ' in text:
        titel, rest = text.split(' :: ')
        if key.startswith('idea_'): return f'<b style="display:inline">{titel}</b><br><i>{rest}</i>'
        if key.startswith('adult_'): return f'<h3>{titel}</h3>{rest}'
        return f'<b>{titel}</b><span>{rest}</span>'
    return text

vorlage = pathlib.Path('anleitung.html').read_text('utf-8')
keys = set(re.findall(r'\{\{(\w+)\}\}', vorlage)) - {'lang', 'img'}
for lang, wake in SPRACHEN.items():
    t = laden(lang)
    assert set(t) == keys, f'{lang}: fehlt {sorted(keys - set(t))}, zu viel {sorted(set(t) - keys)}'
    werte = {k: html(k, v, lang, wake) for k, v in t.items()} | {'lang': lang, 'img': f'../img/{lang}'}
    seite = re.sub(r'\{\{(\w+)\}\}', lambda m: werte[m[1]], vorlage)
    pathlib.Path(f'out/anleitung-{lang}.html').write_text(seite, 'utf-8')
