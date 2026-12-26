# Skills

Ready-made skills for Schlaumeier, one folder per language. Fertige Skills für den Schlaumeier, ein Ordner je Sprache.

| | [de](de) | [en](en) | [es](es) | [fr](fr) | [it](it) |
|---|---|---|---|---|---|
| Times tables quiz | [einmaleins](de/einmaleins.txt) | [times_tables](en/times_tables.txt) | [tablas](es/tablas.txt) | [tables](fr/tables.txt) | [tabelline](it/tabelline.txt) |
| Bedtime story | [gutenacht](de/gutenacht.txt) | [bedtime](en/bedtime.txt) | [cuento](es/cuento.txt) | [histoire](fr/histoire.txt) | [buonanotte](it/buonanotte.txt) |
| Football: table, last and next match of your club | [fussball](de/fussball.txt) | [football](en/football.txt) | [futbol](es/futbol.txt) | [football](fr/football.txt) | [calcio](it/calcio.txt) |
| Live football: current scores of one league | [livefussball](de/livefussball.txt) | [live_football](en/live_football.txt) | [futbol_directo](es/futbol_directo.txt) | [foot_direct](fr/foot_direct.txt) | [diretta_calcio](it/diretta_calcio.txt) |
| Music on speakers in the home, through Home Assistant | [musik](de/musik.txt) | [music](en/music.txt) | [musica](es/musica.txt) | [musique](fr/musique.txt) | [musica](it/musica.txt) |
| Timetable: one school day or the whole week | [stundenplan](de/stundenplan.txt) | [timetable](en/timetable.txt) | [horario](es/horario.txt) | [emploi](fr/emploi.txt) | [orario](it/orario.txt) |
| Timetable from a calendar address, for example WebUntis (German only) | [stundenplan_kalender](de/stundenplan_kalender.txt) | – | – | – | – |

**English:** Open the setup page, go to **Skills** and click **Upload**. A single file opens for editing, then click **Save**. Several files are saved right away. The football skill needs your club in its first line and web search switched on. It only finds what the web search returns, so places can be missing. For the timetable skill, enter your subjects in the first lines.

**Deutsch:** Öffne auf der Einrichtungsseite den Reiter **Skills** und klick auf **Hochladen**. Eine einzelne Datei öffnet sich zum Anpassen, danach klickst du auf **Speichern**. Mehrere werden gleich gespeichert. Der Fußball-Skill braucht in der ersten Zeile deinen Verein und eine eingeschaltete Websuche. Er zeigt nur, was die Websuche findet, deshalb können Plätze fehlen. Beim Stundenplan trägst du in den ersten Zeilen deine Fächer ein.

**Live football:** Enter your club, and change the league in the data address if needed: `ger.1` and `ger.2` for the Bundesliga and 2. Bundesliga, `eng.1` Premier League, `esp.1` LaLiga, `fra.1` Ligue 1, `ita.1` Serie A, `aut.1` Austria, `ger.dfb_pokal` DFB-Pokal, `uefa.champions` Champions League. There is no German 3. Liga. It needs no web search. The scores come from ESPN's public but undocumented interface, so it may stop working without notice.

**Live-Fußball:** Trag deinen Verein ein und ändere bei Bedarf die Liga in der Datenadresse: `ger.1` und `ger.2` sind Bundesliga und 2. Bundesliga, die anderen stehen oben. Die 3. Liga gibt es dort nicht. Der Skill braucht keine Websuche. Die Stände kommen von der öffentlichen, aber nicht dokumentierten Schnittstelle von ESPN und können deshalb ohne Vorwarnung ausfallen.

**Stundenplan aus dem Kalender** (nur Deutsch): Liest den Stundenplan von einer iCal-Adresse. Trag sie in die Datenadresse des Skills ein und nimm diesen Skill statt des anderen Stundenplans. In WebUntis erstellst du sie unter **iCal-Abo verwalten**, wenn die Schule das freigeschaltet hat. Der normale öffentliche Link geht nicht, er verlangt eine Anmeldung. WebUntis lässt ausgefallene Stunden weg: Trag im Skill die normale Woche ein, dann erkennt der Schlaumeier sie ([so geht das](../doku/Skills.md#stundenplan-mit-ausfall)). Die Adresse ist wie ein Passwort, gib die ausgefüllte Datei also nicht weiter. Die KI sieht die Stunden, aber nicht die Adresse.

**Music:** Plays music on speakers such as Sonos and controls them. It needs [Home Assistant with Music Assistant](../doku/Smart-Home.md#musik) (guide in German) and, for example, Spotify Premium. Always name the room: "Play the album Thriller in the kitchen". Without a room, Schlaumeier plays the MP3s on its memory card. It also switches a radio in Home Assistant on, off, louder and quieter, without Spotify. Spotify and real speakers are not tested yet.

**Musik:** Spielt Musik auf Lautsprechern wie Sonos und steuert sie. Der Skill braucht [Home Assistant mit Music Assistant](../doku/Smart-Home.md#musik) und zum Beispiel Spotify Premium. Nenn immer den Raum: „Spiel das Album Thriller in der Küche“. Ohne Raum spielt der Schlaumeier die MP3s von der Speicherkarte. Ein Radio in Home Assistant schaltet er auch ohne Spotify ein, aus, lauter und leiser. Spotify und echte Boxen sind noch nicht getestet.

Write your own: [doku/Skills.en.md](../doku/Skills.en.md) · Eigene Skills schreiben: [doku/Skills.md](../doku/Skills.md)
