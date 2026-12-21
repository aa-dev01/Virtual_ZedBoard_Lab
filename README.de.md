<div align="center">

[English](README.md) | **Deutsch**

# Virtual ZedBoard Lab

**Ein ZedBoard auf deinem Bildschirm: Öffne dein VHDL-, Verilog- oder Vivado-Projekt, lege Schalter um und beobachte LEDs, Pmods, VGA und Signalverläufe, ohne echtes Board.**

![C++20 / C11](https://img.shields.io/badge/C%2B%2B20%20%2F%20C11-GCC%20%2F%20Clang-00599C?style=flat-square&logo=cplusplus&logoColor=white)
![SystemC 3.0.2](https://img.shields.io/badge/SystemC-3.0.2-2E7D32?style=flat-square)
![Verilator 5.052 + GHDL 6.0.0](https://img.shields.io/badge/RTL-Verilator%205.052%20%2B%20GHDL%206.0.0-E65100?style=flat-square)
![SDL3 + OpenGL 3.3](https://img.shields.io/badge/Studio-SDL3%20%2B%20OpenGL%203.3-5C6BC0?style=flat-square&logo=opengl&logoColor=white)
![Linux](https://img.shields.io/badge/Plattform-Linux-37474F?style=flat-square&logo=linux&logoColor=white)

[Download](#download-linux) · [Anleitung für Studierende](docs/STUDENT_GUIDE.de.md) · [Rundgang](#rundgang) · [Aus dem Quellcode bauen](#aus-dem-quellcode-bauen) · [Technik](#technik)

</div>

---

<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/assets/readme/hero-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="docs/assets/readme/hero-light.png">
    <img alt="Das Studio mit einem VHDL-Zähler: das 3D-ZedBoard mit Pin-Beschriftungen, darunter Schalter, Taster und Pmod-Anschlüsse" src="docs/assets/readme/hero-dark.png" width="100%">
  </picture>
</p>

<p align="center">
  <em>Ein VHDL-Zähler mit 100 MHz. Die Beschriftungen am Board sind die Portnamen aus dem Design.</em>
</p>

---

## Was es kann

| Funktion | Das bringt es dir |
| :--- | :--- |
| **3D-ZedBoard (Rev D)** | Schalter, Taster und LEDs lassen sich direkt auf dem Board bedienen. Helles und dunkles Design, Textgröße einstellbar (`Strg` `+` / `-`). |
| **Eigene Projekte öffnen (`Strg+O`)** | Ziehe ein Vivado-Projekt (`.xpr`, `.xpr.zip`), eine HDL-Datei oder einen Ordner auf das Fenster. Fehler werden mit deinen Dateinamen und Zeilen angezeigt. `F5` übersetzt neu. |
| **Deine `.xdc`-Datei gilt** | Pins werden wie in Vivado zugeordnet und auf dem Board beschriftet. Ohne `.xdc` werden übliche Portnamen erkannt. |
| **Echtzeit und Zeitlupe** | 100 MHz in Echtzeit, schneller im Turbo-Modus oder in Zeitlupe (`0,5` bis `100 Hz`), um Zähler Schritt für Schritt zu sehen. |
| **Pmods und VGA** | OLED, Beschleunigungssensor und 7-Segment-Anzeige zum Anstecken, dazu ein virtueller VGA-Monitor. |
| **Logikanalysator** | Signale aufzeichnen und triggern, SPI, I²C und UART dekodieren, Fehler absichtlich einbauen und ihre Wirkung sehen. |
| **ARM und Linux** | Aus dem Quellcode gebaut, simuliert das Projekt auch die beiden Cortex-A9-Kerne mit eigener Firmware oder einem kleinen Linux. |

---

## Download (Linux)

Für eigene VHDL- und Verilog-Designs. Ohne Vivado, ohne selbst zu bauen, etwa 15 MB.

1. Installiere die wenigen Pakete, die das Programm braucht. Ubuntu, Debian: `sudo apt install python3 g++ libfreetype6 libgl1`. Fedora: `sudo dnf install python3 gcc-c++ freetype libglvnd-glx`.
2. Lade `virtual-zedboard-…-linux-x86_64.tar.xz` von der [Release-Seite](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/releases) herunter und entpacke die Datei.
3. Starte im entpackten Ordner `./virtual-zedboard`, oder `./virtual-zedboard example` für ein erstes Design mit Schaltern und LEDs.

Alles Weitere steht auf einer Seite in der [Anleitung für Studierende](docs/STUDENT_GUIDE.de.md). Voraussetzung ist Ubuntu 24.04, Fedora 40, Debian 13 oder neuer auf einem Intel- oder AMD-Prozessor. Der Download enthält die FPGA-Seite (`--profile pl`); für ARM und Linux musst du das Projekt aus dem Quellcode bauen.

---

## Rundgang

| | |
| :---: | :---: |
| ![Projekt öffnen](docs/assets/readme/gallery-open-project.png) | ![VGA-Monitor und Pmods](docs/assets/readme/gallery-vga-pmods.png) |
| **Projekt öffnen:** Vivado-Projekt, HDL-Datei oder Ordner hineinziehen oder ein früheres Projekt wählen. | **Video:** ein VGA-Design auf dem virtuellen Monitor, mit OLED und Beschleunigungssensor an `JA` und `JB`. |
| ![Logikanalysator](docs/assets/readme/gallery-scope-analyzer.png) | ![Ansicht von oben](docs/assets/readme/gallery-top-view.png) |
| **Scope:** Logikanalysator mit Triggern auf Flanken, Werte und unbekannte Pegel. | **Von oben:** helles Design mit den Ports des Projekts am Board. |

### Die wichtigsten Tasten

| Taste | Wirkung |
| :--- | :--- |
| `Strg+1` / `Strg+2` / `Strg+3` | Board, Signalverläufe, VGA-Monitor |
| `Leertaste` · `S` · `Strg+R` | Start/Pause · ein Taktzyklus (10 ns) · Reset |
| `1` bis `8` · Pfeiltasten, `Enter` | Schalter SW7 bis SW0 · Taster |
| `Strg+O` · `F5` | Projekt öffnen · neu übersetzen |
| `P` · `I` · `Strg+K` · `F1` | Pin-Beschriftung · Inspector · Befehlssuche · Hilfe |

Die Oberfläche des Programms ist auf Englisch.

---

## Aus dem Quellcode bauen

Nur nötig, wenn du am Projekt mitarbeiten oder die ARM- und Linux-Profile nutzen willst. Die benötigten Pakete stehen in [Native Fedora Setup](docs/NATIVE_FEDORA.md) und im [Build Guide](docs/BUILD.md) (beide auf Englisch).

```bash
git clone https://github.com/aa-dev01/Virtual_ZedBoard_Lab.git
cd Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4            # SystemC, Verilator, GHDL -> .deps/
python3 scripts/bootstrap_desktop.py --jobs 4    # SDL3, ImGui -> .deps/
cmake --preset studio-release
cmake --build --preset studio-release
python3 scripts/lab.py --build build/studio-release --profile pl
```

Eigenes Design direkt aus dem Terminal öffnen:

```bash
python3 scripts/lab.py --build build/studio-release --profile pl --rtl pfad/zu/rtl --top mein_top --xdc board.xdc
python3 scripts/lab.py --build build/studio-release --profile pl --xpr projekt.xpr.zip
```

> **Öffne nur Designs, denen du vertraust.** Sie werden übersetzt und laufen als Programm mit deinen Benutzerrechten.

---

## Grenzen

- Xilinx-IP-Cores und Block Designs (`.xci`, `.bd`) lassen sich nicht simulieren. Reines VHDL, Verilog und SystemVerilog funktioniert.
- Simuliert wird die Logik, nicht der Chip: Timing und Platzbedarf prüft nur Vivado.
- Windows über WSL2 ist mit dem aktuellen Studio noch nicht getestet. macOS wird nicht unterstützt.

---

## Technik

Die Simulation läuft in einem eigenen Prozess mit SystemC, Verilator und GHDL, getrennt vom 3D-Studio. Architektur, Messwerte, alle Startprofile und die vollständige Tastenbelegung stehen in der [englischen README](README.md) und im [Dokumentationsverzeichnis](docs/INDEX.md).

Die englische README ist maßgeblich, falls sich die beiden einmal unterscheiden.

---

## Lizenz

[MIT](LICENSE). Schriften, mitgelieferte Werkzeuge und fremde Namen sind in [THIRD_PARTY.md](THIRD_PARTY.md) aufgeführt. Dies ist ein unabhängiges Studierendenprojekt und stammt nicht von Digilent, Avnet oder AMD.
