# Smart Home mit Home Assistant

Der Schlaumeier schaltet Steckdosen, Lampen, Heizung, Rollläden und Szenen: „Mach die Stehlampe an“, „Schalte alle Lichter im Bad aus“, „Ist die Steckdose an?“. Dafür braucht er [Home Assistant](https://www.home-assistant.io), ein kostenloses Programm auf einem Rechner in deinem Heimnetz. Es spricht mit den Geräten vieler Hersteller. Der Schlaumeier gibt ihm nur einen Satz weiter, Home Assistant versteht ihn und schaltet.

## Home Assistant starten

Hast du es schon, geh zum nächsten Abschnitt. Sonst reicht ein Linux-Rechner mit Docker, der eingeschaltet bleibt:

```
mkdir -p ~/homeassistant
sudo docker run -d --name homeassistant --restart=unless-stopped --stop-timeout 60 --privileged \
  -e TZ=Europe/Berlin -v ~/homeassistant:/config -v /run/dbus:/run/dbus:ro --network=host \
  ghcr.io/home-assistant/home-assistant:stable
```

Nach ein paar Minuten öffnest du `http://localhost:8123` und legst dein Benutzerkonto an. Andere Wege stehen in der [Installationsanleitung](https://www.home-assistant.io/installation/).

## Schlaumeier verbinden

1. Klick in Home Assistant unten links auf deinen Namen, dann auf **Sicherheit**. Ganz unten bei **Langlebige Zugriffstoken** klickst du auf **Token erstellen** und kopierst den Token. Er wird nur einmal gezeigt.
2. Schließ den Schlaumeier per USB an, öffne `schlaumeier.html` aus dem [neuesten Release](https://github.com/NikolaiRadke/Schlaumeier/releases/latest) in Chrome, Edge oder Firefox und klick auf **Verbinden**.
3. Trag im Reiter **Ort und Termine** unter **Smart Home** die Adresse ein, zum Beispiel `http://192.168.1.20:8123`, und den Token. Nimm die IP-Adresse des Rechners, nicht `localhost` und keinen Namen mit `.local`. `hostname -I` zeigt sie an. Am besten gibst du dem Rechner im Router eine feste Adresse.
4. Klick auf **Speichern und Verbindung prüfen**. Der Schlaumeier fragt Home Assistant und zeigt, welche Geräte er gefunden hat.

Es gilt ab dem nächsten Gespräch, ein Neustart ist nicht nötig.

## Geräte benennen und freigeben

Der Name in Home Assistant ist der Name, den du sagst. Gut sind kurze, eindeutige Namen wie „Stehlampe“. Weitere Namen trägst du beim Gerät als **Aliase** ein.

Home Assistant hört nur bei freigegebenen Geräten auf Sprache. Steckdosen, Lampen und Rollläden sind es normalerweise von selbst, Schlösser nicht. Ändern kannst du das unter **Einstellungen → Sprachassistenten → Verfügbarkeit**. Gib nichts frei, was nicht jeder im Raum schalten darf: Der Schlaumeier erkennt nicht, wer spricht, und die Kindersicherung sperrt das Smart Home nicht.

## Steckdosen und Lampen von Tapo und Kasa

1. Richte das Gerät zuerst mit der Tapo-App im selben WLAN ein und gib ihm dort einen guten Namen.
2. Schalte in der App die Kompatibilität mit Drittanbietern ein. Der Schalter steckt auf der Profilseite (letzter Reiter unten rechts oder Profilbild oben links) bei den Diensten von Drittanbietern. Auf Englisch heißt er „Third-Party Compatibility“.
3. In Home Assistant: **Einstellungen → Geräte & Dienste**. Meist ist es unter „Entdeckt“ schon da, sonst **Integration hinzufügen → TP-Link Smart Home** und die IP-Adresse eingeben.
4. Melde dich mit E-Mail und Passwort deines TP-Link-Kontos an. Groß- und Kleinschreibung zählt auch bei der E-Mail.

Meldet Home Assistant „Unsupported device“ mit `TPAP`, ist dieser Schalter aus. Ist er schon an, hilft es manchen, ihn aus- und wieder einzuschalten.

## Musik

Mit [Music Assistant](https://www.music-assistant.io), einem kostenlosen Zusatz zu Home Assistant, startet und steuert der Schlaumeier Musik auf Lautsprechern im Heimnetz, zum Beispiel von Sonos: „Spiel das Album Thriller in der Küche“, „Pausiere die Musik in der Küche“, „Mach die Musik im Wohnzimmer leiser“. Die Musik kommt aus der Box, nicht aus dem Schlaumeier.

> Am Gerät geprüft ist die Steuerung eines Internetradios. Spotify und eine echte Box sind noch nicht getestet, nur ein nachgebauter Lautsprecher.

Du brauchst Spotify Premium, das kostenlose Spotify reicht nicht.

1. Starte Music Assistant auf demselben Rechner wie Home Assistant. Er sollte mindestens 4 GB Arbeitsspeicher haben und muss im selben Netz sein wie die Boxen:
   ```
   mkdir -p ~/musicassistant
   sudo docker run -d --name musicassistant --restart=unless-stopped \
     -v ~/musicassistant:/data --network=host ghcr.io/music-assistant/server
   ```
2. Öffne `http://localhost:8095` und leg dein Konto an. Füg unter **Settings → Music** Spotify hinzu und folge den Schritten ([Hilfe](https://www.music-assistant.io/music-providers/spotify/)). Sonos-Boxen findet Music Assistant normalerweise selbst ([Hilfe](https://www.music-assistant.io/player-support/sonos/)).
3. In Home Assistant: **Einstellungen → Geräte & Dienste**. Music Assistant steht meist unter „Entdeckt“, sonst **Integration hinzufügen → Music Assistant** und die IP-Adresse mit Port 8095 eingeben.
4. Gib jeder Box in Home Assistant ihren Raum (**Bereich**). So wie er dort heißt, sagst du ihn.
5. Gib je Raum nur **einen** Lautsprecher für Sprache frei, und zwar den von Music Assistant. Ist dieselbe Box auch über die Sonos-Integration da, nimm die unter **Verfügbarkeit** heraus. Sonst weiß Home Assistant nicht, welche gemeint ist, und lehnt alle Musikbefehle für den Raum ab.
6. Lade auf der Einrichtungsseite im Reiter **Skills** den Skill [Musik](../skills/de/musik.txt) hoch.

**Internetradios** mit Frontier-Chip (bedienbar mit der App UNDOK) bindest du unter **Integration hinzufügen → Frontier Silicon** ein, ohne Music Assistant und ohne Spotify. Ein- und Ausschalten und die Lautstärke gehen dann per Sprache, einzelne Lieder nicht.

**Raum oder Speicherkarte?** Nennst du einen Raum, ein Radio oder einen Lautsprecher, ist dieses Gerät gemeint, auch bei „leiser“ und „aus“. Ohne Raum („Spiel Bibi Blocksberg“) spielt der Schlaumeier die MP3s von seiner Speicherkarte.

Nicht möglich sind „Was läuft gerade?“ und mehrere Räume im Takt. Nennst du zwei Räume, startet er sie nacheinander. Auf Französisch und Italienisch versteht Home Assistant 2026.2 das Abspielen noch nicht, nimm dafür die neueste Version.

## In Skills

Skills können das Smart Home mitbenutzen, auch zu festen Zeiten:

```
Name: Feierabend
Wann: Wenn jemand Feierabend macht.
Zeit: Mo-Fr 18:00
---
Schalte die Stehlampe ein. Wünsche danach in einem Satz einen schönen Feierabend.
```

Jeder Start zählt als Frage. Was immer pünktlich schalten muss, stellst du besser direkt in Home Assistant als Automatisierung ein.

## Datenschutz

Adresse und Token bleiben auf dem Gerät, stehen nie im Log und gehen nie an den KI-Anbieter. Der Token darf alles, was dein Benutzer darf. Der KI-Anbieter erfährt deine Bitte, die Antwort von Home Assistant und, wenn ein Name nicht passt, die Namen deiner Geräte.

## Wenn etwas nicht geht

| Meldung | Hilfe |
|---|---|
| Unter dieser Adresse antwortet nichts | Läuft Home Assistant? Stimmt die IP-Adresse? Sperrt eine Firewall Port 8123? Hängt der Schlaumeier im Gast-WLAN? |
| lehnt den Token ab | Neuen Token erstellen und eintragen |
| … ist nicht freigegeben | Gerät unter „Verfügbarkeit“ freigeben |
| Musik: „Das habe ich nicht verstanden“ | Hat die Box einen Bereich? Ist je Raum nur ein Lautsprecher freigegeben? |
| Musik: „Keine passenden Inhalte gefunden“ | Findet Music Assistant das auf seiner eigenen Seite? Ist Spotify dort angemeldet? |
| … existiert nicht | Name in Home Assistant prüfen oder einen Alias eintragen |
