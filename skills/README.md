# Skills

Ready-made skills for Schlaumeier, one folder per language. Fertige Skills für den Schlaumeier, ein Ordner je Sprache.

| | [de](de) | [en](en) | [es](es) | [fr](fr) | [it](it) |
|---|---|---|---|---|---|
| Times tables quiz | [einmaleins](de/einmaleins.txt) | [times_tables](en/times_tables.txt) | [tablas](es/tablas.txt) | [tables](fr/tables.txt) | [tabelline](it/tabelline.txt) |
| Bedtime story | [gutenacht](de/gutenacht.txt) | [bedtime](en/bedtime.txt) | [cuento](es/cuento.txt) | [histoire](fr/histoire.txt) | [buonanotte](it/buonanotte.txt) |
| Football: table, last and next match of your club | [fussball](de/fussball.txt) | [football](en/football.txt) | [futbol](es/futbol.txt) | [football](fr/football.txt) | [calcio](it/calcio.txt) |
| Live football: current scores of one league | [livefussball](de/livefussball.txt) | [live_football](en/live_football.txt) | [futbol_directo](es/futbol_directo.txt) | [foot_direct](fr/foot_direct.txt) | [diretta_calcio](it/diretta_calcio.txt) |
| Timetable: one school day or the whole week | [stundenplan](de/stundenplan.txt) | [timetable](en/timetable.txt) | [horario](es/horario.txt) | [emploi](fr/emploi.txt) | [orario](it/orario.txt) |
| Timetable from a calendar address, for example WebUntis | [stundenplan_kalender](de/stundenplan_kalender.txt) | [timetable_calendar](en/timetable_calendar.txt) | [horario_calendario](es/horario_calendario.txt) | [emploi_calendrier](fr/emploi_calendrier.txt) | [orario_calendario](it/orario_calendario.txt) |

**English:** Open the setup page, go to **Skills** and click **Upload**. A single file opens for editing, then click **Save**. Several files are saved right away. The football skill needs your club in its first line and web search switched on. It only finds what the web search returns, so places can be missing. For the timetable skill, enter your subjects in the first lines. Both need firmware 0.9.5 or newer to show tables.

**Deutsch:** Öffne auf der Einrichtungsseite den Reiter **Skills** und klick auf **Hochladen**. Eine einzelne Datei öffnet sich zum Anpassen, danach klickst du auf **Speichern**. Mehrere werden gleich gespeichert. Der Fußball-Skill braucht in der ersten Zeile deinen Verein und eine eingeschaltete Websuche. Er zeigt nur, was die Websuche findet, deshalb können Plätze fehlen. Beim Stundenplan trägst du in den ersten Zeilen deine Fächer ein. Beide brauchen für die Tabellen Firmware 0.9.5 oder neuer.

**Live football:** Enter your club, and change the league in the data address if needed: `ger.1` and `ger.2` for the Bundesliga and 2. Bundesliga, `eng.1` Premier League, `esp.1` LaLiga, `fra.1` Ligue 1, `ita.1` Serie A, `aut.1` Austria, `ger.dfb_pokal` DFB-Pokal, `uefa.champions` Champions League. There is no German 3. Liga. It needs no web search, but firmware 1.0 or newer. The scores come from ESPN's public but undocumented interface, so it may stop working without notice.

**Live-Fußball:** Trag deinen Verein ein und ändere bei Bedarf die Liga in der Datenadresse: `ger.1` und `ger.2` sind Bundesliga und 2. Bundesliga, die anderen stehen oben. Die 3. Liga gibt es dort nicht. Der Skill braucht keine Websuche, aber Firmware 1.0 oder neuer. Die Stände kommen von der öffentlichen, aber nicht dokumentierten Schnittstelle von ESPN und können deshalb ohne Vorwarnung ausfallen.

**Timetable from a calendar:** Reads the timetable from an iCal address. Enter it in the data address of the skill and use this skill instead of the other timetable. WebUntis can offer such an address if the school has enabled it. Create it in the timetable under **Manage iCal subscription** (German: iCal-Abo verwalten), in older versions under **Profile → Data access**. The normal public link does not work, it asks for a login. WebUntis leaves out cancelled lessons, so they are missing instead of being marked. The address is like a password, so don't pass on the edited file. The AI sees the lessons but not the address. Needs firmware 1.0 in its third build or newer (see [NEWS](../NEWS.md)).

**Stundenplan aus dem Kalender:** Liest den Stundenplan von einer iCal-Adresse. Trag sie in die Datenadresse des Skills ein und nimm diesen Skill statt des anderen Stundenplans. WebUntis kann so eine Adresse anbieten, wenn die Schule das freigeschaltet hat. Du erstellst sie im Stundenplan unter **iCal-Abo verwalten**, in älteren Versionen unter **Profil → Freigaben**. Der normale öffentliche Link geht nicht, er verlangt eine Anmeldung. WebUntis lässt ausgefallene Stunden weg, sie fehlen also, statt markiert zu sein. Die Adresse ist wie ein Passwort, gib die ausgefüllte Datei also nicht weiter. Die KI sieht die Stunden, aber nicht die Adresse. Braucht Firmware 1.0 im dritten Stand oder neuer (siehe [NEWS](../NEWS.md)).

Write your own: [doku/Skills.en.md](../doku/Skills.en.md) · Eigene Skills schreiben: [doku/Skills.md](../doku/Skills.md)
