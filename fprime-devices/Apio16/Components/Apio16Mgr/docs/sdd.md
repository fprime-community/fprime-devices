# Device::Apio16Mgr

The Apio16Mgr device component provides a set of ports and port instantiations that configure and interact with the expanded input/output pins provided by the Apio16 hardware.  The Apio16 hardware is an I/O expander with 16 input/output pins that can operate through either I2C or SPI communication protocols.  For Scythe FSW, the Apio16 is hardwired to communicate via the I2C protocol.  This component exposes ports to configure each pin as an input or output port, as well as ports to read or write pin state, either individually or as one mono-configured group.

## Usage Examples

The Apio16Mgr component supports the following interactions:
1. Configuring an individual pin as input or ouput on the Apio16
2. Setting an output to a commanded state
3. Reading an input pin state
4. Setting all output pins to commanded states
5. Reading all input pins and reporting their states

For pin interactions (configuration, in/out), the Apio16Mgr component exposes an array of ports.  Each port corresponds to one pin on the Apio16 hardware.  The mapping of those ports to pins is as follows:
| Port # | Apio16 Pin |
|---|---|
|0|Port0 - Pin 0|
|1|Port0 - Pin 1|
|2|Port0 - Pin 2|
|3|Port0 - Pin 3|
|4|Port0 - Pin 4|
|5|Port0 - Pin 5|
|6|Port0 - Pin 6|
|7|Port0 - Pin 7|
|8|Port1 - Pin 0|
|9|Port1 - Pin 1|
|10|Port1 - Pin 2|
|11|Port1 - Pin 3|
|12|Port1 - Pin 4|
|13|Port1 - Pin 5|
|14|Port1 - Pin 6|
|15|Port1 - Pin 7|

Apio16 pin configuration is exposed through the `Apio16Config` port.  Each pin can be configured as either an input or output pin, and that direction is set by the port parameter `Direction`.  This port is instantiated in `Apio16Mgr` as `configurePin_handler` and performs the following actions:
1. Builds write buffer based on input port number and direction argument
2. Commands write to `Va416x0.I2cController` via output port `write`
3. Asserts that status returned by `Drv.I2c` is `I2C_OK` (FIXME - invalid I2C status should be handled via fault protection or some other mechanism since FSW should not assert on hardware inputs)

Setting an output pin state is exposed through the `Apio16SetPinOut` port.  This port has one parameter `State` that allows the user to set a pin `HIGH` or `LOW`.  This port is instantiated as `out_handler` and performs the following actions:
1. Builds write data buffer based on input port number and state argument
2. Commands write to `Va416x0.I2cController` via output port `write`
3. Asserts that status returned by `Drv.I2c` is `I2C_OK` (FIXME - invalid I2C status should be handled via fault protection or some other mechanism since FSW should not assert on hardware inputs)

Reading an input pin state is exposed through the `Apio16GetPinIn` port.  This port has no parameters but returns `State`.  This port is instantiated as `in_handler` and performs the following actions:
1. Builds a write data buffer to target the Apio16 device with the input register address based on port number and a read data buffer of size 1
2. Commands writeRead to `Va416x0.I2cController` via the output port `writeRead`
3. Returns state based on value returned in read buffer from `Drv.I2cWriteRead`
4. Asserts that status returned by `Drv.I2cWriteRead` is `I2C_OK` (FIXME - invalid I2C status should be handled via fault protection or some other mechanism since FSW should not assert on hardware inputs)

Setting all output pin states is exposed through the `Apio16SetAllPinsOut` port.  This port has one parameter `pinState` that allows the user to set an array of pins individually `HIGH` or `LOW`.  This port is instantiated as `outAll_handler` and performs the following actions:
1. Asserts that all Apio16 pins are configured as output pins.
1. Builds write data buffer based on pin state array.  The pin state array is ordered based on the same array port/pin mapping listed above.  The Apio16 hardware allows writing to the Port-0 and Port-1 registers consecutively in the same I2C write transaction if the register data bytes are written consecutively in the same transaction.
2. Commands write to `Va416x0.I2cController` via output port `write`.
3. Asserts that status returned by `Drv.I2c` is `I2C_OK` (FIXME - invalid I2C status should be handled via fault protection or some other mechanism since FSW should not assert on hardware inputs)

Reading all input pins state is exposed through the `Apio16GetAllPinsIn` port.  This port has no parameters but returns the `pinState` array.  The pin state array is ordered based on the same array port/pin mapping listed above.  This port is instantiated as `inAll_handler` and performs the following actions:
1. Builds a write data buffer to target the Apio16 device with the base input register address and a read data buffer to read both input port registers consecutively.
2. Commands writeRead to `Va416x0.I2cController` via the output port `writeRead`
3. Populates and returns the state values for each pin in a pin state array based on value returned in read buffer from `Drv.I2cWriteRead`
4. Asserts that status returned by `Drv.I2cWriteRead` is `I2C_OK` (FIXME - invalid I2C status should be handled via fault protection or some other mechanism since FSW should not assert on hardware inputs)

### Diagrams
Add diagrams here

### Typical Usage
And the typical usage of the component here

## Class Diagram
Add a class diagram here

## Port Descriptions
| Name | Description |
|---|---|
|`Apio16Config`|This port holds one parameter `Direction` that can be used to configure a pin as input or output.|
|`Apio16SetPinOut`|This port holds one parameter `State` that can be used to set an output pin `HIGH` or `LOW`.|
|`Apio16GetPinIn`|This port is parameter-less but returns the `State` of an input pin.|

## Component States
Add component states in the chart below
| Name | Description |
|---|---|
|---|---|

## Sequence Diagrams
Add sequence diagrams here

## Parameters
| Name | Description |
|---|---|
|---|---|

## Commands
| Name | Description |
|---|---|
|---|---|

## Events
| Name | Description |
|---|---|
|---|---|

## Telemetry
| Name | Description |
|---|---|
|---|---|

## Unit Tests
Add unit test descriptions in the chart below
| Name | Description | Output | Coverage |
|---|---|---|---|
|---|---|---|---|

## Requirements
Add requirements in the chart below
| Name | Description | Validation |
|---|---|---|
|---|---|---|

## Change Log
| Date | Description |
|---|---|
|2025-04-14| Initial Draft |
|2025-04-15| Design Review updates |
|2025-05-08| Design efficiency updates |