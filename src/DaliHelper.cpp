#include "DaliHelper.h"

uint8_t DaliHelper::percentToArc(uint8_t value)
{
    return percentToArc((float)value);
}

uint8_t DaliHelper::percentToArc(float value)
{
    if(value <= 0)
    {
        return 0;
    }
    //Todo also include _max
    double arc = ((253/3.0)*(log10(value)+1)) + 1;
    // a non-zero brightness must never become OFF (0) and must stay below MASK (255)
    if(arc < 1)
        return 1;
    if(arc > 254)
        return 254;
    return roundToInt(arc);
}

uint8_t DaliHelper::arcToPercent(uint8_t value)
{
    if(value == 0)
    {
        return 0;
    }
    //Todo also include _max
    double arc = pow(10, ((value-1) / (253/3.0)) - 1);
    return roundToInt(arc);
}

float DaliHelper::arcToPercentFloat(uint8_t value)
{
    if(value == 0)
    {
        return 0;
    }
    //Todo also include _max
    float arc = pow(10, ((value-1) / (253/3.0)) - 1);
    return arc;
}

float DaliHelper::dpt5ToPercent(uint8_t raw)
{
    return raw * 100.0f / 255.0f;
}

uint8_t DaliHelper::arcToDpt5(uint8_t arc)
{
    if(arc == 0)
        return 0;
    uint8_t raw = roundToInt(arcToPercentFloat(arc) * 255.0 / 100.0);
    // the lamp is on, so never report 0% (DPT 5.001 can not represent < 0.2%)
    return raw == 0 ? 1 : raw;
}

uint8_t DaliHelper::roundToInt(double input)
{
    double temp = input + 0.5;
    return (uint8_t)temp;
}
