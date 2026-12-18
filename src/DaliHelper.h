#pragma once

#include "Arduino.h"

class DaliHelper
{
    public:
		static uint8_t percentToArc(float value);
		static uint8_t percentToArc(uint8_t value);
		static uint8_t arcToPercent(uint8_t value);
		static float arcToPercentFloat(uint8_t value);
		// raw DPT 5.001 byte (0-255) to percent without integer rounding
		static float dpt5ToPercent(uint8_t raw);
		// arc level to raw DPT 5.001 byte; a lamp that is on is never reported as 0
		static uint8_t arcToDpt5(uint8_t arc);
		static uint8_t roundToInt(double input);
};