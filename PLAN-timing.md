# Plan: Timing & Eingabe-Latenz — überarbeitete Fassung

Kern dieses Plans: die zwei gemeldeten Symptome (langsames Cursor-Blinken,
hohe Eingabe-Verzögerung) beheben, mit Messbarkeit und automatisierter
Verifikation. Dazu die weiteren Ideen (Frame-Wait-Yield, E2E-Harness im
Repo, kürzerer Scheduler-Tick) und ein Backlog mit den offenen
Architektur-/Roadmap-Ideen.

## 1. Symptom

- Der BASIC-Cursor blinkt sehr langsam (erwartet: Toggle alle **333 ms** =
  20 IRQs bei 60 Hz).
- Seriell getippte Zeichen brauchen **~1 s und mehr**, bis sie auf dem
  C64-Screen erscheinen.
- Beobachtet auf **echter Pi1-Hardware**.

## 2. Analyse (Befund)

### 2.1 Hauptursache: Round-Robin-Slice-Diebstahl — der C64-Thread bekommt nur ~1/3 CPU

- `src/c64/C64.cpp:62-88` — Frameschleife: 19656 µs Arbeit (Step-Loop +
  Render), danach Busy-Wait auf `PIT::counter()` bis zum Frame-Deadline.
  Korrektes Pacing **nur, wenn der Thread im Frame-Fenster wirklich CPU
  bekommt**.
- `src/threads/Scheduler.cpp:131-190` + `src/devices/PIT.hpp:34` —
  preemptives Round-Robin, Tick = **10 ms**. Jeder lauffähige Thread
  bekommt pro Runde genau ein 10-ms-Slice.
- `src/apps/Shell.cpp:45-53` (`Shell::main`) und `src/apps/Interact.cpp:16-120`
  (`Interact::main`) laufen in Endlos-**Spin-Schleifen ohne je zu yielden**
  → immer lauffähig. Zusammen mit dem C64-Thread (ebenfalls immer
  lauffähig) sind das **3 Threads**.
- Folge: Der C64 erhält ~1/3 der Wandzeit. Die Warteschleife bemerkt das
  Frame-Deadline nur in ihrem eigenen Slice → jedes Frame dehnt sich auf
  **~30 ms** (eine volle Round-Robin-Runde) → **~0.65x Echtzeit**
  (schlimmer, wenn die Arbeitszeit > 10 ms ist und mehrere Slices braucht).

### 2.2 Blinkrate skaliert direkt mit der Geschwindigkeit

- KERNAL `$ea38-$ea3e`: `DEC $cd` / `LDA #$14` / `STA $cd` → Cursor-Toggle
  alle 20 IRQs. Bei korrektem 60-Hz-IRQ-Takt (emuliert gemessen: ~16632
  Zyklen/IRQ) = 333 ms. Die emulierte IRQ-Rate ist also in Ordnung —
  **zu langsame Wanduhr = zu langsames Blinken**.

### 2.3 Struktuelle Verzögerung: 118 ms pro Zeichen

- `src/c64/C64.hpp:79-80` — `HOLD = 4` + `GAP = 2` Frames = 6 × 19.656 ms
  = **118 ms/Zeichen** bei 1x (bei 0.65x: ~180 ms). Eine 11-stellige Zeile
  braucht so ~1-2 s, bis das letzte Zeichen erscheint.

### 2.4 Modell der Verbesserung

| Metrik | vorher (Modell) | nachher (Ziel) |
|---|---|---|
| fps (`c64 fps`) | ~25–34 | 50 |
| IRQ/s | ~40 | 60 |
| Cursor-Toggle | ~500 ms+ | 333 ms |
| Abstand zweier Zeichen | ~180 ms | 59 ms |
| 11-Zeichen-Zeile komplett | ~2 s | < 1 s |
| Input-Polling-Intervall | ≤ 10 ms (nur Tick) | µs (yieldende Rotation) |

## 3. Zielkriterien

- `c64 fps` in QEMU: **fps ≈ 50, irq/s ≈ 60, overruns 0**.
- Zwei Screendumps ~300 ms nach READY: Cursor-Zelle des C64 toggelt.
- Tipp-Test: Zeile bei +1.0 s vollständig auf dem Screen (`c64 screen`
  liest den Screen-RAM über die Serial zurück), Antworten korrekt.
- `make test` grün (1642 + 874) und `make e2e` grün.
- Hardware-Bestätigung per `c64 fps` auf dem Pi1 (Phase 7).

## 4. Umsetzung

### Phase 0 — Instrumentierung: `c64 fps` + `c64 screen`

**`src/c64/C64.hpp` / `C64.cpp`:**
- Public `struct Stats { fps, irq, workAvg, workMax, overruns, preempted, valid; }`
  + `Stats stats() const` (Kopie des letzten abgeschlossenen
  1-Sekunden-Fensters); `_stats.valid = false` im Konstruktor.
- In `main()` pro Frame erfassen:
  - **Arbeitzeit**: `PIT::counter()` um Step-Loop + Render.
  - **Saubere Messung**: nur wenn sich `_switches` (public, `Thread.hpp:35`)
    während der Arbeit **nicht** geändert hat (Thread wurde nicht mitten in
    der Arbeit gewechselt); sonst als `preempted` zählen (verhindert falsche
    Overruns durch Slice-Grenzen).
  - **Overrun**: `work > FRAME` (nur aus sauberen Frames).
  - **IRQ/s**: aufsteigende Flanke von `_cia1.irq() || _vic.irq()` im
    Step-Loop zählen (= Jiffies, bei 1x = 60/s).
  - Alle 1 s Wandzeit: Fenster in `_stats` kopieren, Zähler zurücksetzen.

**Neues Shell-Kommando `c64 screen`:**
- Dump des C64-Screen-RAM (40×25, Screen-Base wie `Screen::render` aus
  VIC `$D018` bestimmt) als Text über `VESA::print` → Serial-Spiegel.
  Screen-Codes nach ASCII (A–Z = 1–26, Digits 0x30–0x39, 0x20 = Space).
- Zweck: Debugging auf Distanz **und** die automatisierte E2E-Verifikung
  (die BASIC-Antwort erscheint nur auf dem C64-Screen, nicht auf Serial).

**`src/apps/Shell.cpp`:**
- Branches `CharTool::equal(_line, "c64 fps")` und `"c64 screen"` neben
  `c64 off`/`c64 regs`/`c64 dis`; `c64 fps` gibt z. B. aus
  `fps 33 irq 40/s` / `work avg 5100 max 9800 us overruns 0 preempted 12`.
- Help-Text um beide Kommandos ergänzen.
- Hinweis: Während der C64 läuft (`display(false)`), spiegelt
  `VESA::print` jeden Text an den Serial-Port (`src/devices/VESA.cpp:348`)
  → automatisch auslesbar.

**Baseline-Messung vor Phasen 2–4** (QEMU, `--report`-Modus des Harness):
erwartet **fps ≈ 33, irq/s ≈ 40** (bestätigt die Diagnose; tiefer, wenn die
Arbeitszeit > 10 ms pro Slice ist).

### Phase 1 — E2E-Harness im Repository

Neu: **`tests/e2e_c64.py`** + Makefile-Ziel **`make e2e`** — der
QEMU-Test wird Teil des Repos statt Einmal-Skript in `/tmp`.

- Startet QEMU headless, z. B.
  `qemu-system-arm -M raspi1ap -m 512 -display none -serial tcp:… -monitor tcp:… -kernel kernel.elf`
  (Flags analog zum bestehenden `qemu`-Ziel, Makefile:49-51).
- Synchronisation über den Serial-Spiegel (Boot-Banner `C64 Pi1 OS`, Echos);
  **keine festen Schlafzeiten**, wo es geht — READY wird per
  `c64 screen` abgefragt, bis `READY.` erscheint (Hinweis: der erste
  PIT-Tick kommt durch `intervalSet`-usDelay erst ~1 s nach `plugin()`,
  siehe Phase 6).
- Ablauf: Boot → `c64` → `~~` → poll `c64 screen` bis READY → `c64` →
  Zeile tippen → `~~` → `c64 screen` (Assertion) → `c64 fps` (Assertion) →
  Screendumps für den Blink-Check.
- Zwei Modi: `--report` (nur ausgeben, für die Baseline **vor** den Fixes)
  und `--assert` (hart, für die finale Verifikation).
- Assertions (hart): `fps ≥ 45`, `irq` 55–65, `overruns 0`;
  `c64 screen` enthält `PRINT 88+11` und `99` sowie `?"HI"` → `HI`;
  zwei Screendumps ~300 ms auseinander unterscheiden sich (Cursor blinkt);
  `ticks/s: 100` (systime intakt).
- Screenshots: `screendump` (PPM); für den Blink-Check reicht Byte-Vergleich
  der beiden Dateien, für die Sichtprüfung konvertieren (ImageMagick).

### Phase 2 — Idle-Yield (Hauptfix)

Mechanik (geprüft): `Calls::calling(Calls::ID::YIELD)` → `svc #2` →
`YieldCall::trigger` (`src/threads/YieldCall.hpp:39-43`) setzt
`Scheduler::_mode = RUNNING` und ruft `Scheduler::switchover()` → der
yieldende Thread wandert ans Ende der Round-Robin-Chain. Verdrahtet in
`Scheduler::init()`, funktioniert von jedem Thread.

- **`Shell::main`** (`src/apps/Shell.cpp:45-53`): im Else-Zweig (keine
  komplette Zeile) `Calls::calling(Calls::ID::YIELD);` +
  `#include "exceptions/Calls.hpp"`.
- **`Interact::main`** (`src/apps/Interact.cpp:16-120`):
  - Eingabe-Zweig von `if (OS::serial->readReady())` auf **`while`**
    (FIFO in einem Durchlauf leeren; `readReady()` fragt direkt das
    HW-Flag ab, `UART0.cpp:127-130`).
  - Am Ende jeder Iteration (nach den Cursor-Blink-Zeilen)
    `Calls::calling(Calls::ID::YIELD);`.

**Effekt:** Rotation wird Shell (µs) → Interact (µs) → C64 (bis zum
nächsten Tick) → … → der C64 bekommt **~99% CPU** → Frame ≈ 19.656 ms →
**1x Echtzeit**. Laufende Befehle (`tryExecute`) bleiben preemptiv.

### Phase 3 — Frame-Wait yielden (C64)

In `C64::main` die Warteschleife statt reinem Spinning:

```cpp
while (PIT::me()->counter() - start < FRAME) {
    Calls::calling(Calls::ID::YIELD);
}
```

- **Nutzen:** Während der Frame-Idle-Zeit rotiert die Chain schnell →
  Shell/Interact werden im µs-Bereich gepollt statt nur beim 10-ms-Tick
  (Input-Latenz sinkt weiter, Serial-FIFO wird häufiger geleert); kein
  MMIO-Busy-Wait.
- **Kosten:** Die Rotation läuft während der Wartezeit auf Hochtouren
  (~3 Switches pro Runde). Prüfen mit `ticks` (`switches/s`): explodiert
  die Zahl messbar und kostet spürbar CPU (QEMU-Messung), die Yield-Schleife
  drosseln (z. B. alle ~100 µs yielden). Deadline-Genauigkeit bleibt
  erhalten (geprüft wird pro Runde).
- Wechselt die Thread-Arbeit nicht (Wert wird **vor** der Schleife
  gemessen) → `c64 fps`-Statistik bleibt sauber.

### Phase 4 — Pro-Zeichen-Zeit halbieren (HOLD/GAP)

- `src/c64/C64.hpp`: **`HOLD 4 → 2`, `GAP 2 → 1`** (39.3 + 19.7 =
  **59 ms/Zeichen**).
- Kommentar aktualisieren:
  - `keyboard()` ändert die Matrix nur zwischen den Frames
    (`C64.cpp:69`, außerhalb der Step-Schleife) → Matrix ist während
    SCNKEY stabil, der Doppel-Lese-Debounce (innerhalb eines Scans) geht
    immer glatt.
  - CIA-Timer-Scan alle ~16.4 ms; Pigeonhole: jedes Intervall >
    Scanperiode enthält ≥1 Scan → 2 Frames gedrückt = ≥2 Scans, 1 Frame
    Pause = ≥1 Scan, der den Release sieht (`$CB` zurückgesetzt → doppelte
    Buchstaben gehen nicht verloren).
- **README mitziehen** (`README.md:236-238`: "for four frames and
  releases it for two" → neue Werte + Begründung).
- **Kontingenz:** Zeigt die E2E verlorene Zeichen → `GAP` auf 2
  zurücksetzen (79 ms/Zeichen) und erneut testen.

### Phase 5 — QEMU-Verifikation komplett

- `make e2e --assert` grün (fps/irq/Typing/Blink/Regression: `~~`,
  `c64 off`, Shell-Kommandos).
- `make test` grün (1642 + 874; Host-Tests steuern die CIA direkt und
  bauen `C64.cpp` nicht mit → von HOLD/GAP/Yield nicht betroffen).
- `ticks`-Sichtprüfung: `ticks/s: 100`, `switches/s` im erwarteten Bereich
  (nach Phase 3 evtl. hoch — siehe Drosselungs-Notiz in Phase 3).

### Phase 6 — Scheduler-Tick verkürzen (Resilienz)

Ziel: selbst wenn mal ein Thread nicht yieldet, maximal **2 ms**
Slice-Diebstahl statt 10 ms. Wichtig: **`OS::systime` bleibt 10-ms-Granularität**
— davon hängen `PIT::delay()`, `stampToTime()` (100/s), der Interact-Cursor
(`now+25`), `snooze()`, das `time`-Kommando und `ps` ab.

- `src/devices/PIT.cpp`:
  - `CONFIG::INTERVALL = 10000` bleibt die **systime**-Granularität:
    `interval()` liefert weiter 10000 (die `delay()`-Formel
    `(ms*1000)/interval()` rechnet gegen `OS::systime`).
  - Neu `CONFIG::SCHEDINTERVALL = 2000` für den Comparator:
    `plugin()` ruft `intervalSet(CONFIG::SCHEDINTERVALL)`; `trigger()`
    re-armt mit `_timerInterval` (2000) und zählt Sub-Ticks:
    `if (++_subTick == 5) { _subTick = 0; OS::systime++; }`,
    `Scheduler::switchover()` weiterhin bei jedem Trigger.
  - Alle `interval()`-Aufrufe prüfen (bisher nur `PIT::delay`).
- Kosten: 500 IRQs/s + 500 Switches/s ≈ <1 % auf dem Pi1.
- Optional mit drin: `plugin()` setzt den ersten Compare bisher mit
  `usDelay = 1000000` → der erste Tick kommt erst ~1 s nach `plugin()`
  (maskiert, solange der Boot länger dauert). Für deterministisches Boot
  auf `0` setzen — im E2E als “Banner bis Shell reagiert”-Messung prüfen.
- Nach dieser Phase erneut `make e2e` laufen lassen (Tick-Erwartungen in
  `ticks`/`c64 fps` gegenprüfen).

### Phase 7 — Hardware-Bestätigung (durch dich)

- Image bauen/deployen, auf dem Pi1: `c64` → tippen (Gefühl) → `~~` →
  `c64 fps` → Werte durchgeben. Erwartung: **fps 50 / irq 60 /
  overruns 0**, Cursor normal, Zeilen fliegen sofort ein.
- `ticks` auf Hardware: `ticks/s: 100`, `switches/s` notieren.

### Phase 8 — Kontingenz: Frame-Arbeit zu langsam (nur wenn nötig)

- Signal: `overruns > 0` (oder `preempted` hoch) **trotz** der Yield-Fixes
  → die Pi1 schafft die 19656 µs Arbeit nicht in 19656 µs.
- Dann an den `c64 fps`-Zahlen profilieren (workAvg/workMax) und z. B.:
  - Dispatch in `Cpu6510::step`/`Opcodes` beschleunigen (Jump-Table /
    computed goto, Hot-Paths inline),
  - `Memory::read/write`-Banking auf eine **Regionentabelle**
    (16 × 4 KiB, neu gesetzt bei `$01`-Änderung) umstellen — siehe Idee C
    in Abschnitt 5,
  - CIA/VIC-`tick` nur bei laufenden Timern,
  - Render-Scan nur bei geändertem Screen/VIC (aktuell schon gediffed,
    nur der 1000-Zellen-Scan läuft pro Frame).
- **Erst nach Messung entscheiden** — separater Follow-up-Auftrag.

## 5. Weitere Ideen (Backlog, zur Abwägung)

### A. Das OS rund um den Emulator schlanker machen

- **Beobachtung:** Die Beispiel-Apps und Tests, die `help` früher
  listete (`graph`, `ant`, `worm`, `turmite`, `clock`, `scrollup`,
  `vesa`, `font`, `double`, …), sind inzwischen entfernt (`c5abd64`,
  aktuell auch `graph`, `scrollup`, `double`). Das OS war größer, als
  eine C64-Appliance braucht.
- **Optionen:**
  1. `help` unterteilen (`help c64` zeigt nur den relevanten Satz) —
     minimaler Aufwand, keine Funktionen verloren.
  2. Kompilierprofil (`CONFIG_MINIMAL`), das die Grafik-/Test-Apps weglässt
     — Präzedenz: Commit `c5abd64` (“Drop the demo and test apps …”).
  3. Apps dauerhaft entfernen (richtungsweisend, braucht Entscheidung).
- **Nutzen:** kleineres Image, weniger Threads/Code im Weg, “Appliance”-
  Gefühl; die Shell bleibt fürs Debuggen erhalten.
- Priorität: niedrig (nice-to-have), unabhängig vom Kernplan.

### B. Shell aufgeben und die BASIC-Shell nutzen

- **Idee:** Boot direkt in den C64 (Auto-Start `c64`), Eingabe nur noch
  über BASIC — die Shell entfällt als sichtbare Zwischenschicht.
- **Konflikt (bewusst vom User genannt):** Debugging wäre weg —
  `c64 regs/dis/fps/screen`, `kill`, `ps`, `mem`, `break/fault`.
- **Lösungsansätze zur Abwägung:**
  1. Mini-Debug-Monitor hinter `~~` (nur die `c64 …`- und
     Diagnose-Kommandos) statt der vollen Shell.
  2. Shell optional per Kompilierflag; Bluescreen bleibt kernseitig und
     funktioniert ohnehin ohne Shell (`q` zurück).
  3. Auto-Start mit `~~`-Rückweg: im Normalbetrieb sieht man nur den C64,
     Debuggen bleibt einen Tilde-Tastendruck entfernt.
- Status: **Diskussionspunkt**, kein Teil der Kern-Umsetzung.

### C. Adressraum des Pi 1:1 auf den Emulator abbilden (Prefix)

- **Idee:** Das OS arbeitet ohne MMU — man könnte die C64-Adressen um ein
  Prefix erweitern (`piAddr = PREFIX | c64Addr`) und den 64-KiB-Bereich
  fest im Pi-Adressraum verankern: direkter Load/Store statt
  Übersetzungslogik.
- **Nutzen:**
  1. Sehr schnelle Speicherzugriffe → Kandidat für Phase 8 (Performance).
  2. Debugger/Dumps/QEMU-Monitor können den C64-Speicher direkt an einer
     festen Adresse ansprechen (`xp`), DMA-artige Inspektion.
  3. Klare Trennung: der Emulator-Speicher ist ein sichtbarer Block.
- **Einschränkung:** Das **Banking bleibt nötig** (Basic/Kernal/Char/IO
  über `$01`/PLA) — ohne MMU ist das nicht per Seiten-Offset zu lösen.
  Umsetzung daher als **Regionentabelle**: 16 Einträge × 4 KiB, die bei
  `$01`-Änderung neu gesetzt werden → `read(addr)` = 2 Loads statt
  Banken-Branches; das Prefix sichert die feste Pi-Basisadresse.
- Status: Architektur-Idee; speist Phase 8 und macht `c64 screen`/Dumps
  einfacher. Vor einer Umsetzung kurze Messung, ob der Speicherzugruck
  überhaupt der Engpass ist.

### D. C64-Rand (Border) nur oben und unten — links/rechts fehlt

- **Beobachtung:** Die Randfarbe (`$D020`, Border) erscheint nur oben
  und unten (je 40 px), links und rechts fehlt sie — ein echter C64
  zeigt den Rand auf **allen vier Seiten**.
- **Ursache (geprüft):** `Screen::render` (`src/c64/Screen.cpp:79-102`)
  füllt den ganzen Framebuffer mit der Randfarbe und zeichnet das Bild
  zentriert: `WIDTH = COLS*8*SCALE = 640` = die **volle** Breite des
  640×480-FB → `left = (640−640)/2 = 0`, kein Pixel Rand seitlich;
  oben/unten `top = (480−400)/2 = 40`. Es ist kein Zeichenfehler,
  sondern eine Skalierungs-Frage.
- **Geometrie:** C64-Textbild 320×200, sichtbarer Bereich **384×272**
  (Rand ca. 32 px links/rechts, 36 px oben/unten). Bei Skalierung 2
  bräuchte der volle Bereich **768×544** → passt nicht in 640×480.
- **Optionen:**
  1. **Skalierung 1,5:** 384×272 ×1,5 = 576×408 → passt in 640×480,
     Rand überall (32/36 px). Zelle 8×8 → **12×12 (ganzzahlig)** ✓, aber
     jedes C64-Pixel wird 1,5× (uneinheitlich 1/2 px breit) und der Text
     schrumpft auf 75 % der heutigen Größe.
  2. **Höherer FB-Modus beim `c64`:** `VESA::init` zur Laufzeit kann
     800×600 (`vesa x`, `Shell.cpp:303-307`, bewährt) → 384×272 ×2 =
     768×544 passt ✓, Rand auf allen Seiten, Lesbarkeit wie heute.
     `c64` schaltet auf 800×600, `c64 off` zurück auf 640×480 (oder
     Boot-Default ändern). Offene Punkte: Konsolen-Neuanordnung nach
     Moduswechsel, Screen-Diff-Cache (`_valid`) invalidieren, QEMU- und
     Hardware-Test des 800×600-Mailbox-Aufrufs.
  3. Skalierung 1 (384×272): klein, aber exakt und einfach.
  4. Wie heute (nur oben/unten).
- **Empfehlung:** Option 2 — beibehält Skalierung 2 (gute Lesbarkeit)
  und liefert den echten vierseitigen Rand; Aufwand klein (ein
  `VESA::init` im `c64`-Pfad plus Rückkehr). README/`Screen.hpp`-Kommentar
  ("fills 640x400 … with the border color around it") dann mitziehen.
- Status: **erledigt** — allerdings über den radikal einfacheren Weg:
  800x600 ist jetzt die **einzige** Auflösung (`VESA::init()` ohne
  Parameter, `vesa x` und `font x` raus, andere Fonts gelöscht). Damit
  entfällt die Moduswechsel-Option ganz, das Bild (640x400) wird in
  800x600 zentriert und der Rand automatisch 80 px links/rechts, 100 px
  oben/unten — exakt die Proportionen der realen sichtbaren Fläche.
  Siehe auch die Hardware-Verifikation unten (Phase 7).

### E. Pi1 rechnet zu langsam: 19 fps statt 50 (Caches aus)

- **Befund (Phase 7, echtes Gerät über /dev/ttyUSB0):** `c64 fps`
  zeigt **fps 19, irq 23/s, late ~34 ms** (QEMU: 51 / 60 / 8 µs).
  Rechnung auf: Arbeit pro Frame ≈ 19,656 ms + 34 ms = **~54 ms**
  (bestätigt sich über `late = Arbeit − FRAME`, sobald der `work`-Stat
  wieder zählt — der zählte bisher nur ununterbrochene Frames und
  wurde bei 2-ms-Präemption immer übersprungen, jetzt repariert).
  Alles skaliert einheitlich: irq 23 ≈ 60 × 0,38, fps 19 ≈ 50 × 0,38.
- **Ursache (Verdacht):** Der Kernel läuft **ohne MMU und ohne
  Caches** (Makefile: "The kernel runs without the MMU",
  `startup.S` hat keinen Cache-Setup, nur CP15-Lesezugriffe für
  Abort-Diagnose). Jeder Instruktions- und Datenzugriff geht direkt
  nach SDRAM — auf dem 700-MHz-ARM1176 der einzige naheliegende
  Grund, warum dieselbe Arbeit 2,75× länger dauert als in QEMU.
- **Hebel (Backlog):**
  1. **D-Cache/I-Cache aktivieren** — auf ARMv6 prinzipiell möglich,
     braucht aber CP15-Setup, Cache-Invalidierung und geprüfte
     Speicherattribute für die Peripherie-Bereiche (strongly ordered).
     Potenzial: ein Vielfaches an Geschwindigkeit; Risiko: hoch
     (Fehl-Speicherattribute hängen die Hardware). Vorher: kurze
     Benchmark-Schleife (laufende `work`-Messung), um den Gewinn
     quantifiziert zu haben.
  2. Emulations-Heißpfad optimieren (`Cpu6510::step`, `vic.tick`) —
     nur messen, wenn der Cache nichts bringt.
  3. Bei 19 fps bleiben und nur die Eingabe-Latenz als Ergebnis
     verbuchen (die ist erreicht, siehe Phase 7).
- Status: **Backlog, höchste Priorität für die Bildrate** — Blockiert
  das Ziel "~50 fps auf Hardware"; QEMU-Ziel (≥45) ist erreicht.

### F. Sondertasten und Tastenkombinationen über die Serial

- **Befund:** `Keymap::find` deckt nur ab, was ein ASCII-Zeichen hat
  (Buchstaben, Ziffern, RETURN via `\n`, DEL via 0x7F, RUN/STOP via
  0x03). Ohne eigenen Code fehlen: **F1-F8, CRSR↑↓←→, HOME, INST,
  C=, CTRL (der Farbwechsel!), RESTORE**. Zudem verbraucht Interact
  die ESC-Sequenzen des Terminals (`_cnt>0`) für die Konsole — sie
  erreichen `toC64()` nie.
- **Idee 1 — ESC-Sequenzen an die C64 weiterreichen:** Wenn die C64
  die Tastatur hat, sammelt Interact die Sequenz bis zum Endbyte
  (0x40-0x7E) und reicht sie statt an die Konsole an die Maschine:
  - `ESC[A/B/C/D` → CRSR↑/↓/←/→ (↑ und ← sind SHIFT+CRSR —
    `KeyPos.shift` kann das schon)
  - `ESC[11~` … `ESC[24~` → F1-F12; die C64 hat vier F-Tasten,
    F2/F4/F6/F8 = SHIFT+die jeweilige Taste (ebfalls `KeyPos`)
  - `ESC[H` / `ESC[1~` → HOME, `ESC[2~` → INST (SHIFT+DEL)
  - Aufwand: Interacts ESC-Parser wird zum allgemeinen Sammler;
    xterm/kitty/alles senden diese Sequenzen, Terminal-unabhängig.
- **Idee 2 — sticky Modifikatoren über Steuerbytes:** Seriell hat
  kein Key-up, ein Byte-Stream aber kann Zustand tragen. Steuerbytes
  0x00-0x1F liefert jedes Terminal zuverlässig:
  - **0x00 (Ctrl+Space / Ctrl+@)** → **CTRL halten** (Matrix 7/2),
    bis zum erneuten Drücken — damit gehen CTRL+Farbtaste („Schrift-
    farbe umschalten"), CTRL+INST usw.
  - **0x0C (Ctrl+L)** → C= halten (Matrix 7/5)
  - **0x1E (Ctrl+6)** → RESTORE-Puls — braucht einen eigenen
    NMI-Pfad (die RESTORE-Taste hängt nicht an der Matrix, sondern
    an der NMI-Leitung; `setNmi()` sieht aktuell nur CIA2) —
    Unterpunkt mit eigenem Aufwand.
  - Umsetzung: ein `_held`-Bitfeld in `C64`, beim Toggle einmal
    `_cia1.key(7, 2, true)` — kein Warteschlangen-Weg, die Taste
    bleibt einfach gedrückt; ein Statushinweis (`ctrl: on`) auf der
    Serial. `~~` bleibt unberührt (Tilde hat auf der C64 keine Taste).
  - In der Shell (C64 nicht an der Tastatur) 0x00 ignorieren statt
    in die Zeile zu schreiben (harte Kante der Zeilen-Queue).
- Offen: welche Steuerbytes dein Terminal wirklich sendet
  (Ctrl+Space → 0x00 ist Standard), ob SHIFT-Lock zusätzlich soll.
- Status: **umgesetzt** — Interact sammelt Sequenzen allgemein bis
  zum Endbyte (ESC ESC bricht ab), `Shell::toC64Seq` reicht sie an
  `Keymap::findSequence` (Pfeile, F1-F8 inkl. SS3-Schreibweise,
  HOME/INST/DEL, PgUp/PgDn bleiben Konsole), die Sticky-Toggles
  (0x00/0x0C/0x0F/0x1E) schreiben ihren Zustand im Input-Thread und werden
  in `C64::keyboard()` auf die Matrix gesetzt (Ein-Schreiber-je-
  Variable, kein CriticalSection), RESTORE pulst über
  `Cpu6510::setNmi` (edge-getriggert, ein Frame). Der Host-Test
  `testKeySeq` prüft jede Sequenz gegen die Decode-Tabellen des
  ROMs, der E2E sendet Pfeil/F1/0x00 und sieht `ctrl: on/off`.
  In der Shell bleiben 0x00/0x0C/0x0F/0x1E draußen (Interact-Ignore).
  SHIFT-Lock wurde nachgeschoben: **0x0F (Ctrl+O)** hält SHIFT, sticky
  wie CTRL/C= — damit gehen SHIFT+Buchstabe (Grafikzeichen),
  C=+SHIFT+Buchstabe (zweiter Satz) und SHIFT+C= (Satzwechsel);
  siehe PLAN.md M4 und den Eintrag im `c64`-Hinweis.

### G. Ein oder zwei digitale Joysticks an den GPIOs

- **Voraussetzungen (geprüft):** Der Gpio-Treiber kann Eingaben mit
  Pull-up (`function(FUNCTION_IN)`, `pull(PULL::UP)`,
  `getFromRegister(GPLEV0)`). Genutzt werden die GPIOs derzeit nur
  von `Power.cpp` bei `halt` (alle Pins auf Ausgang); **GPIO14/15
  belegt die serielle Konsole (UART0), alles andere ist frei.**
  Die CIA-Modellierung (`Cia::pins()`, `key()`) lässt sich um
  Joystick-Bits erweitern.
- **Elektrik:** Digital-Stick an DE-9 wie am Original: Pin 1/2/3/4/5
  = up/down/left/right/fire, Pin 8 = GND; die Taster verbinden den
  jeweiligen Pin mit Masse → **Eingang + interner Pull-up, active
  low**. Nichts angeschlossen = high = inaktiv, auch beim Ziehen des
  Steckers sicher (kein beschriebener Ausgang, kein Kurzschluss).
- **Emulation:** neue `Cia::joystick(port, bits)` erzwingt PA0-4
  (Stick 2, `$DC00`) bzw. PB0-4 (Stick 1, `$DC01`) nach unten — auf
  dem Original teilen sich die Leitungen die Tastaturmatrix, das
  Verhalten ist damit authentisch. Gelesen wird pro Frame in
  `C64::keyboard()`; bei 19-50 fps ist das gleichzeitig die
  Entprellung (Mikroschalter prellen < 5 ms). Falls ein Stick
  zappelt: zwei aufeinanderfolgende gleiche Messungen verlangen.
- **Pin-Vorschlag (nur Konstanten, änderbar):**
  - Stick 1 (C64-Port 1): **GPIO 17, 18, 22, 23, 24**
  - Stick 2 (C64-Port 2, die meisten Spiele): **GPIO 5, 6, 12, 13, 16**
  - jeweils up/down/left/right/fire, GND liegt direkt daneben auf
    dem Header. GPIO14/15 (Serial), 0/1 (ID-EEPROM), 2/3 (I2C)
    bleiben unangetastet.
- **Diagnose:** Shell-Kommando `joy` zeigt die rohen Pin-Stände —
  die Lötarbeit ist ohne laufende C64 testbar.
- **Hinweis zu Backlog E:** Wenn die Caches aktiviert werden,
  brauchen GPIO- und alle anderen Peripherie-Register beim MMU-Setup
  strongley-ordered Attribute — dort gehört das mitgedacht.
- Offen: Pinbelegung gegen deine Stecker/Dosen bestätigen; ob ein
  oder zwei Sticks (der Code trägt beide von Anfang an).
- Status: **umgesetzt** — `src/devices/Joystick.{hpp,cpp}` ( Pins
  wie oben, einmalige Konfigurierung lazy beim ersten Lesen),
  `Cia::joystick(port, bits)` erzwingt PA0-4/PB0-4 in den Port-
  Reads, `C64::keyboard()` liest beide Sticks pro Frame, Shell-
  Kommando `joy` zeigt die Rohwerte. QEMU liest schwebende Eingaben
  ohne Pull-Up-Emulation als LOW (= alle Tasten gedrückt, was die
  Matrix in Phantom-Tasten ertränkt und das Tippen legt — im E2E
  reproduziert); deshalb wirft `Joystick::read` unmögliche Samples
  (up+down oder left+right gleichzeitig, keine Federkreuz-Führung
  kann das) als „kein Stick" ab. Auf Hardware löst der Pull-Up das
  ohnehin, der Greifer greift dort nie. Erledigt, Hardware-Test
  offen (Phase 7).

## 5a. Phase 7: Hardware-Verifikation (2026-12-28, /dev/ttyUSB0)

Ergebnisse gegen das laufende `kernel.img` auf dem Pi1 (Serial 115200,
Kommandos über die Seriell-Spiegelung):

- **PIT/Scheduler ✓:** `ticks` → `ticks/s: 100`, `triggers/s: 500`,
  `cmp in us` im 2-ms-Fenster — kein Drift (97 behoben), kein Freeze,
  auch während der C64-Thread läuft (`threads: 3`).
- **Eingabe-Latenz ✓:** Echo eines Zeichens nach **2 ms**,
  Kommando-Roundtrip (`rev`) ~1 ms — vorher ~1 s. Der
  Round-Robin-Diebstahl ist auf Hardware behoben.
- **Zeilen-Warteschlange ✓:** partielle Eingaben ohne `\n` bleiben
  liegen und werden korrekt als eine Zeile ausgeführt, sobald `\n`
  kommt (Fall `? xrevc64 fps` im Protokoll — Testfehler, kein Systemfehler).
- **`toC64`-Verhalten ✓:** nach `c64` gehen alle Zeichen in die
  C64-Matrix (Echo über den Spiegel), `~~` gibt die Tastatur zurück —
  wie dokumentiert.
- **Bildrate ✗:** `c64 fps` → 19 fps, irq 23/s, late ~34 ms — siehe
  Backlog-Item E.
- Offen für den nächsten Durchlauf: `vesa x`/`font x` müssen als
  unbekannt antworten, die Konsole in C64-Glyphen (Groß-/Kleinbuchstaben
  bleiben erhalten), `fb: 800x600 … virtual=800x1200` in der
  Serial-Diagnose, Rand auf allen vier Seiten am Bildschirm.

## 6. M4/M5-Ausblick (Roadmap)

- **Video (M4):** Bitmap-Modus, Sprites, Multicolor-Text in
  `Screen::render` (aktuell nur Textzellen). Abhängig von stabilem
  Timing — ohne Echtzeit flackert Bildmaterial genauso wie heute der
  Cursor.
- **PRG-Laden (M4): done** — `ramdisk` listet die Dateien von
  `sdcard/ramdisk.bin` (Name, Load-Adresse, Größe), `load <file.prg>`
  kopiert eine in den Speicher der laufenden Maschine; das Image
  baut `tools/mkramdisk` aus `prg/`, die Firmware lädt es nach
  `config.txt` an 0x100000 (Heap beginnt erst bei 0x180000,
  `src/link.ld`). Nur noch optional: SD/FAT als andere Quelle.
- **SD/FAT (M4, optional):** ersetzt die eingebettete RAM-Disk.
- **Sound (M5):** SID + PWM-Audio. **Braucht stabile Echtzeit als
  Voraussetzung** — der Timing-Fix hier ist damit indirekt Vorarbeit.
- Reihenfolge-Empfehlung: erst dieser Plan (Phase 0–7), dann M4-Video/PRG.

## 7. Doku-Updates (bei den jeweiligen Phasen mitziehen)

- `README.md` Shell-Kommandos: `c64 fps`, `c64 screen` ergänzen.
- `README.md:236-238` Tastaturpfad: Vier/Zwei-Frames-Text auf
  HOLD/GAP neue Werte umstellen.
- `README.md` “Run”: `make e2e` dokumentieren.
- `PLAN.md` bleibt unverändert (Milestones); dieser Plan lebt als eigene
  Datei daneben.

## 8. Commit-Reihenfolge (Vorschlag)

1. `c64 fps` + `c64 screen` inkl. Help-Text (Phase 0) — Baseline messen.
2. `tests/e2e_c64.py` + `make e2e` im `--report`-Modus (Phase 1).
3. Yield in `Shell::main`/`Interact::main` (Phase 2).
4. Frame-Wait-Yield in `C64::main` (Phase 3).
5. `HOLD`/`GAP` + README-Text (Phase 4).
6. Harness auf `--assert` umstellen, grün (Phase 5).
7. Scheduler-Tick 2 ms (Phase 6).
8. Hardware-Bericht (Phase 7) → Entscheidung über Phase 8.

## 9. Risiken

- Yield-Kette: `Calls::calling(YIELD)` wird bisher nur per `call x`
  getestet — E2E deckt den echten Gebrauch ab; bei Problemen zuerst den
  Shell-Yield isoliert revertieren.
- Frame-Wait-Yield: hohe `switches/s` → bei Bedarf drosseln (Phase 3).
- HOLD/GAP zu aggressiv → verlorene Tasten → Kontingenz GAP=2.
- Scheduler-Tick: `interval()`/`systime`-Kopplung ist heikel — nur
  Comparator und Sub-Tick-Zähler ändern, `interval()` weiter 10000;
  danach `ticks`, `time`, `ps`, Clock-Verhalten gegenprüfen.
- `while (readReady())` in Interact: bei Dauer-Stream (Paste deutlich
  größer als das 16-Byte-FIFO) kann Interact lange durchlaufen —
  interaktives Tippen (~10 Z/s) ist unkritisch.
- QEMU ≠ Hardware: Der Round-Robin-Bug ist umgebungsunabhängig (QEMU
  reproduziert ihn); die finale Bestätigung liefert `c64 fps` auf dem Pi1.
