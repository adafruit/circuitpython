How much RAM importing a library takes on a CircuitPython board: an experimental, unofficial tool

You need Python 3.9 or newer; on Linux also libsdl2-2.0-0:i386 (the armhf package, for a Raspberry
Pi: libsdl2-2.0-0:armhf; on a 64-bit Raspberry Pi OS first sudo dpkg --add-architecture armhf, then
sudo apt install libc6:armhf libsdl2-2.0-0:armhf).

Libraries must be .mpy files: the lib folder of an unpacked CircuitPython library bundle, or your own
library compiled with mpy-cross. In this folder:

    python measure.py adafruit_scd30 --lib path/to/bundle/lib --board pybadge
    python measure.py adafruit_scd30 --lib path/to/bundle/lib --board pybadge --parts
    python measure.py adafruit_scd30 --lib path/to/bundle/lib --board pybadge --html scd30.html

Boards: circuitplayground_express, pybadge, adafruit_fruit_jam, adafruit_feather_esp32s3_tft.

    own                the library alone: compare versions of a library by it
    in this program    what the import added in this test; it depends on the program
    with its imports   also the libraries it imports

On a connected board (pip install pyserial; close the serial monitor; code.py is not changed):

    python measure.py adafruit_scd30 --lib path/to/bundle/lib --device E:

The whole guide: "Measuring the RAM of a library" in
https://github.com/MakerClassCZ/cp-desktop-lab/blob/desktop/ports/desktop/README.md
