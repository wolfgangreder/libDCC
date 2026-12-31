# Glossary

## Model railway terms

| Term | Stands for | Meaning |
|---|---|---|
| ACK | acknowledge | Confirmation from the decoder. In service mode a current pulse of about 6 ms, in RailCom a short data code. |
| Aspect | – | The picture a signal shows, such as stop or proceed. |
| Consist | – | Several locomotives running together under one shared address. |
| CV | configuration variable | Numbered one-byte setting in a decoder, for example CV 1 = short address. |
| Cutout | – | Gap of about 0.45 ms after a DCC packet in which the station switches off the track voltage so decoders can send RailCom data. |
| DCC | Digital Command Control | The digital signal on the track that carries both power and commands. The only protocol this library supports. |
| DECUP | Decoder Update | ZIMO's older firmware update protocol. Not DCC. |
| F0–F68 | function 0–68 | Switchable decoder functions such as light or sound. |
| MDU | Multi Decoder Update | ZIMO's current firmware update protocol. Not DCC, except for its start sequence. |
| NMRA | National Model Railroad Association | US association that publishes the original DCC standards (S-9.x). |
| POM | programming on the main | Reading and writing CVs on the normal track, addressed to one decoder. |
| Preamble | – | Series of 1 bits before each packet that the decoder synchronises to. |
| RailCom | – | Feedback from decoder to station during the cutout. Channel 1 carries the address, channel 2 replies and data. |
| RCN | RailCommunity standard | Standards of RailCommunity, the association of digital model railway manufacturers, for example RCN-213 for accessory decoders. |
| Service mode | – | Programming on a separate track, without an address. |
| STAT1 | status 1 | RailCom message with the current state of an accessory. |
| ZIMO | – | Austrian manufacturer whose CV numbering the examples follow. |
| ZSU | ZIMO Sammel-Update | ZIMO's file format for firmware updates. |

## Chip and software terms

| Term | Stands for | Meaning |
|---|---|---|
| API | application programming interface | The functions, types and hooks you use to work with the library. |
| AVR DD, DA, DB | – | Current Microchip AVR chip families, for example AVR64DD32. |
| CI | continuous integration | Automatic builds and tests after each change. |
| CRC | cyclic redundancy check | Checksum that detects transmission errors. |
| EEPROM | electrically erasable programmable read-only memory | Memory that keeps its content without power; a usual place for CVs. |
| Event system | – | Connects chip peripherals directly, without using the CPU. |
| FLMAP | flash mapping | Register field that selects which 32 KB block of flash is visible as normal memory on chips with more than 32 KB (AVR64DD). |
| Hook | – | A function you write and the library calls. |
| ICP | input capture pin | Pin whose edges are timestamped by a timer in hardware. |
| INT | external interrupt | Pin that triggers an interrupt on an edge. |
| ISR | interrupt service routine | Function that runs when an interrupt occurs. |
| LTO | link-time optimization | Optimizes the whole program when linking. |
| PWM | pulse-width modulation | Switching an output on and off quickly to control motor speed or brightness. |
| PORTMUX | port multiplexer | Selects which pins a peripheral uses. |
| TCB | timer/counter type B | Timer on newer AVR chips that measures pulse lengths. |
| UART | universal asynchronous receiver-transmitter | Serial interface; sends the RailCom data. Called USART in the datasheets. |
| ZCD | zero-cross detector | Peripheral on AVR DD that detects the polarity change of the track signal, with the track connected through a resistor. |
