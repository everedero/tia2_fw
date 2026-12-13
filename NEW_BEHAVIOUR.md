New firmware requirements:
* Start tia2 by pressing on "+" like before.
* Radio on tia2 in ON at startup.
* Blink slowly while radio is listening.
* Radio can be turned off from the tia 2 device with a triple click. In this case, blink rapidly 5 times to significate understanding.
* Remote only send packages to change modes or intensity.
* Remote does not use the motor.
* Tia2 device implements the modes internally. Mode or intensity can be changed either by the local button press or by the remote package.
* 1 button interface on the device:
  * Single, short press: change mode
  * Long press: decrease intensity
  * Very long press: turn off
  * Double press: increase intensity
  * Triple press: turn off radio
* 3 button interface on the remote:
  * + increases intensity
  * - decreases intensity
  * MODE changes the mode (increment)
  * MODE and "-" simultaneously change mode, but decrement.
  * "+" and "-" long press simultaneously send a package to tell the device to stop listening to radio
  * Long press on "-" turns off the remote.

From the previous implementation
* drop all accelerometer stuff
* drop the "pseudo-random" mode
* drop the motor feedback from the remote
