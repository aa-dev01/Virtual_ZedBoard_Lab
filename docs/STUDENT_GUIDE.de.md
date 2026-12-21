[English](STUDENT_GUIDE.md) | **Deutsch**

# Anleitung für Studierende

Ein ZedBoard auf deinem Bildschirm. Öffne dein VHDL- oder Verilog-Design, lege einen Schalter um und sieh, wie die LED leuchtet. Du brauchst dafür weder ein Board noch Vivado.

## 1. Was du brauchst

- 64-Bit-Linux auf einem Intel- oder AMD-Prozessor: Ubuntu 24.04, Fedora 40, Debian 13 oder neuer
- Etwa 400 MB freien Speicherplatz, das meiste davon für den C++-Compiler
- Python 3, einen C++-Compiler und zwei Grafikbibliotheken. Einmal installieren:

| System | Befehl |
| :--- | :--- |
| Ubuntu, Debian, Mint | `sudo apt install python3 g++ libfreetype6 libgl1` |
| Fedora | `sudo dnf install python3 gcc-c++ freetype libglvnd-glx` |
| Arch | `sudo pacman -S python gcc freetype2 libglvnd` |

Windows (über WSL2) wurde mit dieser Version noch nicht getestet. macOS wird nicht unterstützt.

## 2. Installieren und starten

1. Lade `virtual-zedboard-…-linux-x86_64.tar.xz` von der [Release-Seite](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/releases) herunter.
2. Entpacke die Datei, zum Beispiel in deinem persönlichen Ordner. Das geht per Doppelklick oder im Terminal:
   ```bash
   tar -xf virtual-zedboard-*-linux-x86_64.tar.xz
   cd virtual-zedboard-*-linux-x86_64
   ```
3. Starte das Programm:
   ```bash
   ./virtual-zedboard
   ```

Falls etwas fehlt, sagt dir das Programm, was du installieren musst. Zum Entfernen löschst du einfach den Ordner.

## 3. Dein erstes Design

```bash
./virtual-zedboard example
```

Das öffnet `example/switches_and_leds.vhd`. Beim ersten Start wird das Design übersetzt, das dauert ein paar Sekunden.

1. Klicke auf dem Board auf einen Schalter oder drücke eine Taste von `1` bis `8`. Die LED darüber leuchtet.
2. Halte die mittlere Taste auf dem Board (oder die `Enter`-Taste) gedrückt. Jetzt zeigen die LEDs einen laufenden Zähler.
3. Öffne `example/switches_and_leds.vhd` in einem Editor und ändere `led <= sw;` zu `led <= not sw;`. Speichere und drücke im Studio `F5`. Das neue Design ersetzt das alte.

## 4. Dein eigenes Projekt öffnen

Drücke `Strg+O` oder ziehe eines davon auf das Fenster:

- ein Vivado-Projekt (`.xpr`) oder ein Projektarchiv (`.xpr.zip`)
- einen Ordner mit deinen `.vhd`- oder `.v`-Dateien und einer `.xdc`
- eine einzelne VHDL- oder Verilog-Datei

Im Terminal geht es auch: `./virtual-zedboard pfad/zu/mein_projekt.xpr`

**Pins:** Deine `.xdc`-Datei wird wie in Vivado verwendet. Ohne sie werden die Ports nach Namen zugeordnet: `clk`, `sw`, `led`, `btnc`, `btnu`, …

## 5. Die wichtigsten Tasten

| Taste | Wirkung |
| :--- | :--- |
| `Strg +` / `Strg -` | Text größer oder kleiner |
| `Leertaste` | Start oder Pause |
| `S` | Ein Taktzyklus (10 ns) |
| `1` bis `8` | Schalter SW7 bis SW0, von links nach rechts |
| Pfeiltasten, `Enter` | Taster |
| `Strg+1` / `Strg+2` / `Strg+3` | Board, Signalverläufe, VGA-Monitor |
| `F5` | Neu übersetzen, nachdem du den Code geändert hast |
| `F1` | Alle Tastenkürzel |

Die Oberfläche des Programms ist auf Englisch.

**Zu schnell für das Auge?** Dein Design läuft mit 100 MHz. Wähle oben neben der Uhr eine Zeitlupe, dann siehst du einen Zähler Schritt für Schritt.

## 6. Wenn etwas nicht klappt

| Problem | Lösung |
| :--- | :--- |
| Ein Fehler beim Übersetzen | Die Meldung nennt Datei und Zeile. Dort korrigieren, speichern, `F5` drücken. |
| Eine LED oder ein Schalter tut nichts | Drücke `I`. Der Tab **Board** zeigt Eingänge ohne Pin. Vergleiche die Namen in deiner `.xdc` mit deinen Ports. |
| „Uses Xilinx IP“ | IP-Cores (Clocking Wizard, Block RAM Generator, …) und Block Designs lassen sich hier nicht simulieren. Nimm stattdessen reines VHDL oder Verilog. |
| Die 3D-Ansicht ist langsam oder bleibt schwarz | Starte mit `./virtual-zedboard --software`. Das ist langsamer, läuft aber ohne Grafiktreiber. |
| Etwas anderes | Führe `./virtual-zedboard doctor` aus und füge die Ausgabe in ein [Issue](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/issues) ein. Sie enthält Angaben zu deinem System, lies sie also vorher durch. |

## 7. Was es nicht ersetzt

Das Programm ist zum Lernen und Testen zu Hause gedacht. Es simuliert deine Logik, nicht den Chip: Es prüft weder das Timing noch den Platz auf dem Chip, und auch nicht, ob Vivado das Design annimmt. Teste dein Design vor einer Abgabe in Vivado und auf dem echten Board.

Öffne nur Designs, denen du vertraust. Sie werden übersetzt und laufen als Programm mit deinen Benutzerrechten.
