# Prototype Android application
This folder hosts a prototype application that'll be wired on the Bluetooth SPP profile and decode the custom text protocol.
It'll be a simpler version of the final Volute App, which will embed more functionality.

The point here is to try out:
* Acquiring data through the board's auto logging mode
* Acquiring data via custom commands
* Configuring the board via custom commands (through the Bluetooth Classic SPP mode, Android only)
* Display the temperature data on a chart


## Design guidelines
This application will have its own C# core projects:
* VoluteProtocolClient - a C# client that maps all the endpoints provided by the Volute prototype client protocol and that allows to send commands over a Bluetooth link from the host device (Android only for SPP profiles, Android + iOS for Bluetooth GATT endpoints).
* VoluteProtocolClient.Tests - a NUnit project that tests the Protocol project via Unit Testing. It checks contracts are met and generally secures development.