# Skills for Schlaumeier

*🇩🇪 Deutsche Fassung: [Skills.md](Skills.md)*

Skills teach Schlaumeier new things without changing the firmware. A skill is a small text file in Schlaumeier's memory. It says **when** the skill applies and **what** Schlaumeier should do then.

Examples: a times tables quiz, a bedtime story, a vocabulary trainer, family recipes or a guessing game.

Ready-made skills in five languages are in the folder [`skills`](../skills).

## How it works

Schlaumeier only knows the **name** and the **"When"** of each skill. If a request matches, it loads the skill's instructions and follows them until the topic is finished. That keeps it fast and cheap, even with many skills.

Say just "Skills" after the wake word and it shows the list of installed skills. "Skill times tables" starts one directly, the name only has to be roughly right.

Skills work from the next conversation on. No restart is needed.

## Creating a skill

1. Connect Schlaumeier via USB and open `tools/schlaumeier.html` in Chrome, Edge or Firefox.
2. Click **Connect**, then the **Skills** tab.
3. Click **New** and fill in the fields:
   - **Name:** a short title, such as "Bedtime story". The file name is made from it automatically.
   - **When:** the situations the skill is for.
   - **Instructions:** what Schlaumeier should do.
4. Click **Save**.

**Insert example** gives you a finished template to change.

## Structure of the file

The setup page saves each skill as `skills/<filename>.txt`. You can also write the files on your computer and load them through the setup page (see "Sharing skills"):

```
Name: Bedtime story
When: When someone wants a story to fall asleep to.
---
Tell a short, calm bedtime story of at most two minutes.
- First ask who the main character should be.
- No suspense, no villains, everything ends well.
- End with "Sleep well!".
```

- `Name:` and `When:` come first, then a line with `---`, and below it the instructions.
- File name: only lowercase letters a–z, digits, `_` and `-`, at most 24 characters, ending in `.txt`.
- Save it as UTF-8. Every normal text editor does that.
- The head can also contain `Time:`, `Data:` and `Fields:`, see below.
- Limits: at most 20 skills, each at most 8 KB.

## A good "When"

Schlaumeier uses the "When" to decide whether the skill applies. Describe the situation the way someone would ask:

- Good: "When someone wants to practise French vocabulary or be tested on it."
- Too vague: "French". Then the skill may also start for "What is dog in French?".
- Too narrow: "When someone says 'start vocabulary test'." Then it only reacts to exactly this sentence.

## Good instructions

Write the instructions as if you were explaining them to a friendly person:

- **Short sentences and bullet points.** One rule per line.
- **Describe the steps:** how it starts, what happens after each answer, when it ends.
- **One thing at a time.** In quizzes and games, ask only one question and wait for the answer.
- **Write for listening.** Everything is read aloud, so no tables, links or emojis.
- **Say who it is for,** such as "for a child aged 8".
- **Define the end,** such as "After five questions, say how many were right."

You don't have to set the language: Schlaumeier always answers in the language you chose on the setup page.

## Tools a skill can use

You can call all built-in tools by name in the instructions. The names are German in every language, so write them exactly as shown:

| Tool | What it does | What you can specify |
|---|---|---|
| `zeige_an` | Show something on the display | Kind (`text`, `zahl` = number, `liste` = list, `tabelle` = table, `balken` = bars or `qr`), title, content |
| `bild` | Photo from Wikipedia | Search term |
| `eigenes_bild` | One of your [own pictures](Bilder.md) | Name of the picture |
| `abspielen` | MP3 from the SD card. The conversation ends after it, so put it last | Title, chapter; also resume, stop and list |
| `timer` | Set a timer, for example for brushing teeth or cooking | Duration, name; duration 0 cancels it |
| `erinnere` | Reminder, the device rings then | Date and time, text |
| `liste` | Shopping or to-do list | Add, remove, show or clear; the to-do list also for one person |
| `merke`, `vergiss` | Remember something permanently, or forget it | Note or keyword |
| `termine` | Read appointments from your [calendars](Kalender.md), the next 60 days | Day, number of days, search word, calendar |
| `wetter` | Weather in your town, today and the next two days | |
| `abfahrten` | Next bus and train departures | Stop, line; your home stops if left out |
| `verbindung` | Route by bus and train from door to door | Destination, start, time, departure or arrival |
| `zuhause` | Switch or check plugs, lights and more, through [Home Assistant](Smart-Home.md) | A sentence such as "Turn on the floor lamp" |
| `suche` | Look something up on the internet | Search query |
| `verbrauch` | Questions and cost of today and this month, battery level | |
| `lautstaerke` | Louder, quieter or a fixed value | 0 to 100 |
| `einstellung` | Change a setting permanently | Voice, personality, place, search, quiet time, follow-up questions, stops or home address |
| `ruhe` | Switch off microphone and wake word. The conversation ends after it | Until which hour |

Some only exist if what they need is there: `termine` needs a calendar, `zuhause` Home Assistant, `eigenes_bild` a saved picture, `abspielen` an SD card with MP3s, and `suche` needs web search switched on. With Gemini, web search is not called `suche`, so better write "search the internet" there. The parental controls always block `einstellung`, and `suche` and `bild` until you allow them.

You ask for a table with "zeige_an, art tabelle". It is best to give a pattern, one line per entry with the columns separated by `|`, such as `1|8:00|Maths`. A `>` at the start highlights a row, a `-` on its own is a divider. At most 7 columns and 10 rows fit, and many columns need short texts. If it gets too wide, tables with up to three entries show the details below the name, others are shortened. The [timetable](../skills/en/timetable.txt) shows both. This needs firmware 0.9.5 or newer.

The most reliable way to get a table from the internet is `#websuche`. If the first line of the instructions says that, Schlaumeier runs them as a search itself and shows the result directly. Say what to look for, give a pattern with `Title:` and rows with `|`, and say which row gets a `>`. Afterwards it only reads out the essentials. The [football](../skills/en/football.txt) skill works this way.

Examples: "Show each question on the display with zeige_an." or "At the end, set a timer for two minutes with timer."

## Data from the internet

Some websites offer their data in a form that programs can read. If the head of the skill contains such an address, Schlaumeier loads the data itself and passes it to the AI together with the instructions. This is more precise than a web search and costs no search.

```
Name: School holidays
When: When someone wants to know when the next school holidays are.
Data: https://openholidaysapi.org/SchoolHolidays?countryIsoCode=DE&subdivisionCode=DE-BE&languageIsoCode=EN&validFrom={date}&validTo={date+200}
Fields: startDate, endDate, text
---
Say when the next holidays start, what they are called and how many days are left.
Show the next three holidays with zeige_an, art tabelle, each row with name, first and last day without the year, such as Easter|22/3|2/4.
```

`DE-BE` stands for Berlin in Germany. Other countries and regions have their own codes.

- **`Data:`** an address starting with `https://` or `http://`, at most three such lines. Schlaumeier only reads there, it sends nothing.
- **`Fields:`** only these fields reach the AI, separated by commas. That keeps the answer fast and cheap. Without this line everything is passed on, at most 6000 characters per address.
- **Placeholders:** `{date}` becomes 2026-12-25, `{date+7}` is a week later, and there are `{year}`, `{month}` and `{day}`.
- **`{value}`** stands for what someone asks about, such as a postcode or a word. Explain in the "When" what is meant. If it is missing, Schlaumeier asks.
- **Calendars:** an iCal address works too (`https://` or `webcal://`). Schlaumeier turns it into a list of appointments for today and the next 13 days, with time, title and place. Cancelled appointments are marked "CANCELLED". `Fields:` has no effect here. Unlike the calendars from the setup page, these appointments don't appear on the idle screen.
- JSON works best, plain text and CSV work too. Normal web pages are not suitable, use web search for those.

The AI gets the data, but not the address. Still, don't pass on a skill file if the address contains a personal key. And only install skills from others if you know the addresses in them.

## Timetable with cancelled lessons

If the first line of the instructions says `#timetable`, Schlaumeier itself compares your normal week with the calendar under `Data:`. It shows the day as a table and says what is cancelled, which lessons take place and when they end. The AI only reads it out.

```
Name: Timetable
When: When someone asks about the timetable, cancelled lessons or when school is over. Call it again for every question.
Data: https://example.org/my-class.ics
---
#timetable
Monday: 08:00-09:30 English, 09:55 Maths, 10:40 PE
Tuesday: 08:45 History, 09:30-09:45 Break duty, 09:55 Art
Wednesday: free
```

- **One line per weekday**, lessons separated by commas: the start, or start and end, then the subject. Without an end, a lesson takes 45 minutes. 90 minutes in a row are a double lesson.
- **Write the subject** as it appears in the calendar. Upper and lower case and spaces don't matter. If something else is in the calendar at the same time, it reports a change.
- **Cancelled** means that a lesson is in the normal plan but missing from the calendar, or cancelled there. Anything under 35 minutes, such as a break duty, is only shown.
- **If a day is missing** or a line can't be read, it says so instead of claiming that nothing is cancelled. For a day off, write `free`.
- **You can ask** about today, tomorrow, a weekday or a date, even far ahead. Without a day it takes the next school day.
- The week must always be the same. It can't compare plans with alternating weeks. Other lines in the instructions are ignored.
- Without `Data:` it simply shows the normal plan.

This needs firmware 1.0, fourth build, or newer (see [NEWS](../NEWS.md)).

## Starting on its own

With `Time:` a skill starts at set times without anyone asking:

```
Name: Good morning
When: When someone wants to know what's on today.
Time: Mon-Fri 07:00
---
Say good morning. Get the weather with wetter and the next departures with abfahrten.
Sum both up in at most three short sentences and say whether a jacket or an umbrella is needed.
```

- The time can look like this: `07:00` (every day), `Mon-Fri 07:00, Sat 09:30`, `Mon, Wed 18:00`, `weekdays 07:00` or `weekend 10:00`. At most six times.
- Schlaumeier has to be switched on and connected to Wi-Fi. It does not wake itself up when it is off.
- During a conversation, a story or quiet time, the skill waits up to ten minutes. After that it is skipped this time.
- Each start counts as one question and costs as much as one. Once the daily limit is reached, it does not start.

You don't have to write either by hand: on the setup page you find both under **Start on its own, data from the internet**. This needs firmware 0.9.8 or newer.

## Two more examples

```
Name: Guess the animal
When: When someone wants to play a guessing game with animals.
---
You think of an animal and the player has to guess it.
- The player asks yes-or-no questions, you only answer Yes, No or A little.
- After ten questions you give a hint.
- When the animal has been guessed, show a photo of it with bild.
```

```
Name: Grandma's recipes
When: When someone asks for one of Grandma's recipes: apple pie or potato soup.
---
Read the matching recipe step by step and wait after each step until someone says "next".
Show the ingredients as a list with zeige_an.

Apple pie: 200 g flour, 100 g butter, ...
Potato soup: 1 kg potatoes, ...
```

## If a skill doesn't start

- **Not recognised:** Make the "When" more general, or say the name of the skill when you ask, such as "Let's play guess the animal".
- **Starts too often:** Make the "When" narrower.
- **Missing completely:** Did you save it? The file name has to follow the rules above, and there has to be text below the head. It only works from the next conversation on.
- **Does not start on its own:** When switched on, the log says "Skill <name> startet von selbst" (starts on its own) or "Zeit nicht verstanden" (time not understood).
- **Check the log:** At the start of a conversation it says "skills: N Skills", and when loading one "Skill <name> geladen" (loaded).

## Sharing skills

A skill file is plain text. To install one, open the **Skills** tab of the setup page and click **Upload**. A single file opens for editing, then click **Save**. If you choose several, they are saved right away.
