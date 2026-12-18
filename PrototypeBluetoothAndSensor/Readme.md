# Early prototypes
This folder embeds the few board prototypes I used to try out some some of the modules I had in my spare stash (such as the HC-06 and HC-05 and one MAX6675 thermocouple breakout board).

The point of those early prototypes (hand-wired on double sided perforated boards) was to check software interfaces and common configurations, to see if the HC-0X family can be used paired to a smartphone to log temperature data, perform onboard calibration, etc.

# Test Pico Thermocouple and bluetooth
This small hand wired project aims to test several variants of HC-05/6 modules and up to 2 individual temperature probes.

![Top view](pictures/top_view.jpg)

## How it works
### Hardware layout
This small board carries 2x5pins (2.54mm standard pitch) header sockets allowing to connect up to 2 MAX6675 thermocouple breakout boards (as you can find on cheap e-commerce websites).
It also features a 1x6 pins (2.54mm) header socket to plug in either a HC-05 or HC-06 board, and a raspberry pi pico as the microcontroller board.

2 buttons are also present, along with a single external status led (the onboard Led is also used).

#### Power cycling
One of the buttons pulls the Pico 3.3V_Enable signal to ground when pressed ; this has the effect of powering down all sensors and the pico itself (this 3.3_EN pin directly controls the PMIC).
> Note that this won't affect the HC-0x as it needs the USB rail to power its internal LDO, thus bypassing the 3.3V power rail of the Pico.

#### Debounced button
The other button is in a low-side switch configuration and is debounced via a 100nF capacitor, wired as an input of the Pico.

### What it does so far
This little board will start acquiring data from the MAX6675 sensor(s) and log data to the serial console and the bluetooth HC-0x module.
The HC-0x modules are configured upon startup with a new name "Pico-Temp-01" and their pairing code is the standard 1234.

Once connected to the serial stream via a Bluetooth-SPP compatible application, you can monitor the live data.

Here is an example of an early dataframe provided by the device:
```txt
# TEMP, <time (s)> , <temp °C> , raw data
TEMP,3468.65,21.25,raw=0x2a8
TEMP,3468.90,21.25,raw=0x2a8
TEMP,3469.15,20.75,raw=0x298
TEMP,3469.40,21.25,raw=0x2a8
TEMP,3469.65,21.50,raw=0x2b0
TEMP,3469.90,21.00,raw=0x2a0
TEMP,3470.15,21.25,raw=0x2a8
TEMP,3470.40,21.25,raw=0x2a8
```

# Pictures
![](pictures/top_view_2.jpg)

A bit of a mess of wires ... :smile:
![](pictures/bottom_view.jpg)

# Host unit tests
The ring buffer (`src/ring_buffer.*`) and sliding window (`src/sliding_window.*`) libraries have
unit tests that run on the host PC, no hardware needed:

```sh
pio test -e native
```

They live in `test/test_ring_buffer/` and `test/test_sliding_window/` and use the Unity framework
through the `native` environment (see `platformio.ini`). They are excluded from the physical `pico`
environment via `test_ignore`, so `pio test -e pico` keeps targeting the board only.
