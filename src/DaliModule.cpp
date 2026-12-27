#include "DaliModule.h"
#include "RgbwHelper.h"
#include <cctype>
#include "OpenKNX/DateTime.h"

#ifdef ARDUINO_ARCH_ESP32
#include "NetworkModule.h"
#endif

uint32_t daliActivity = 0;

const std::string DaliModule::name()
{
    return "Dali";
}

// You can also give it a version
// will be displayed in Command Infos
const std::string DaliModule::version()
{
    return openknx.info.humanFirmwareVersion(true);
}

// will be called once
// only if knx.configured == true
void DaliModule::setup(bool conf)
{
    #ifdef ARDUINO_ARCH_ESP32
        openknxNetwork.webserver.addMenuItem("Dali Wiki", "https://github.com/OpenKNX/GW-REG1-Dali/wiki");
    #endif

    if (!conf)
        return;

    for (int i = 0; i < ChannelCount; i++)
    {
        channels[i].init(i, false);
        channels[i].setup();
    }

    for (int i = 0; i < GroupCount; i++)
    {
        groups[i].init(i, true);
        groups[i].setup();
        groups[i].setMembers(channels);
    }

    for (int i = 0; i < HclCurveCount; i++)
    {
        curves[i].setup(i);
    }

#ifdef FUNC1_BUTTON_PIN
    openknx.func1Button.onShortClick([this] { 
        logDebugP("Func Button pressed short");
        uint8_t sett = ParamDGW_funcBtn;
        handleFunc(sett);
    });
    openknx.func1Button.onLongClick([this] { 
        logDebugP("Func Button pressed long");
        uint8_t sett = ParamDGW_funcBtnLong;
        handleFunc(sett);
    });
    openknx.func1Button.onDoubleClick([this] {
        logDebugP("Func Button pressed double");
        uint8_t sett = ParamDGW_funcBtnDbl;
        handleFunc(sett);
    });
#endif
}

#ifdef FUNC1_BUTTON_PIN
void DaliModule::handleFunc(uint8_t setting)
{
    switch (setting)
    {
    case PT_clickAction_on:
        logDebugP("Broadcast on");
        daliMaster.sendCommand(BroadcastAddress, Dali::Command::RECALL_MAX, true);
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    case PT_clickAction_off:
        logDebugP("Broadcast off");
        daliMaster.sendCommand(BroadcastAddress, Dali::Command::OFF, true);
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    case PT_clickAction_toggle:
        _currentToggleState = !_currentToggleState;
        logDebugP("Broadcast toggle %i", _currentToggleState);
        daliMaster.sendCommand(BroadcastAddress, _currentToggleState ? Dali::Command::RECALL_MAX : Dali::Command::OFF, true);
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    case PT_clickAction_lock:
        logDebugP("Locking Device");
        _currentLockState = true;
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    case PT_clickAction_unlock:
        logDebugP("Unlocking Device");
        _currentLockState = false;
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    case PT_clickAction_lock_toggle:
        _currentLockState = !_currentLockState;
        logDebugP("Toggle Lock Device %i", _currentLockState);
        _currentIdentifyDevice = 0;
        // openknx.info1Led.errorCode();
        break;
    }
}
#endif

void DaliModule::setup1(bool conf) {
    pinMode(REG1_APP_PIN7, INPUT);
    daliDll.init(REG1_APP_PIN6, REG1_APP_PIN7);
    daliMaster.init();
}

#ifdef DALI_NO_TIMER
bool __isr __time_critical_func(daliTimerInterruptCallback)(repeating_timer *t)
{
    DaliBus.timerISR();
    return true;
}
#endif

void DaliModule::loop(bool configured)
{
    OpenKNX::DateTime currentTime = openknx.time.getLocalTime();
    if (currentTime.minute != _lastTimeMinute)
    {
        _lastTimeMinute = currentTime.minute;
        for (int i = 0; i < HclCurveCount; i++)
            curves[i].loop();
    }

    if (_addressing.loop())
        return;

    loopBusState();

    // TODO remove if scan moved to core1
    if (!configured)
        return;

    if (!_gotInitData)
    {
        if (millis() > 1000)
            loopInitData();
        return;
    }

    for (int i = 0; i < ChannelCount; i++)
    {
        channels[i].loop();
        channels[i].loop1();
    }
    for (int i = 0; i < GroupCount; i++)
    {
        groups[i].loop();
        groups[i].loop1();
    }
}

void DaliModule::loop1(bool configured)
{
    // Only here: the data link layer must be processed by a single task
    daliDll.process();
    daliMaster.process();
}

void DaliModule::loopInitData()
{
    DaliChannel& channel = channels[_initDataIndex];
    _initDataIndex++;

    if (channel.isConfigured())
    {
        if (_initDataIndex == 0)
            daliMaster.sendArc(BroadcastAddress, DaliHelper::percentToArc((uint8_t)10), true);

        uint16_t groupBits = 0;
        int16_t resp = getInfo(channel.channelIndex(), Dali::Command::QUERY_GROUPS_0_7);
        if (resp < 0)
        {
            logErrorP("Dali Error %i: Code %i", _initDataIndex - 1, resp);
            return;
        }
        groupBits = resp;

        resp = getInfo(channel.channelIndex(), Dali::Command::QUERY_GROUPS_8_15);
        if (resp < 0)
        {
            logErrorP("Dali Error %i: Code %i", _initDataIndex - 1, resp);
            return;
        }
        groupBits |= resp << 8;
        channel.setGroups(groupBits, this->groups);

        resp = getInfo(channel.channelIndex(), Dali::Command::QUERY_MIN_LEVEL);
        if (resp < 0)
        {
            logErrorP("Dali Error %i: Code %i", _initDataIndex - 1, resp);
            return;
        }
        else
        {
            channel.setMinArc(resp);
            logDebugP("CH%i set min to %i", _initDataIndex - 1, resp);
        }

        resp = getInfo(channel.channelIndex(), Dali::Command::QUERY_ACTUAL_LEVEL);
        if (resp < 0)
        {
            logErrorP("Dali Error %i: Code %i", _initDataIndex - 1, resp);
            return;
        }
        else
        {
            channel.setGroupState(DaliChannel::AllGroups, (uint8_t)resp);
        }
    }

    if (_initDataIndex >= ChannelCount)
    {
        _initDataIndex = 0;
        _gotInitData = true;
        _daliStateLast = 1;
        logInfoP("Finished init");
    }
}

#ifdef INFO2_LED_PIN
void DaliModule::loopError()
{
    bool error = false;
    for (int i = 0; i < ChannelCount; i++)
    {
        if (channels[i].hasError())
        {
            error = true;
            break;
        }
    }
    // TODO
    // if (error)
    //     openknx.info2Led.on();
    // else
    //     openknx.info2Led.off();
}
#endif

int16_t DaliModule::getInfo(byte address, uint8_t command, uint8_t additional)
{
    _daliStateLast = millis();
    uint32_t respId = daliMaster.sendCommand(address, command | additional, false, true);
    Dali::Response resp = daliMaster.getResponse(respId);

    while (resp.state == Dali::ResponseState::WAITING || resp.state == Dali::ResponseState::SENT)
    {
        daliMaster.process();
        resp = daliMaster.getResponse(respId);

        if(resp.state == Dali::ResponseState::NO_ANSWER)
        {
            logErrorP("Got no response from channel %i", address);
            return -1;
        }

        if(resp.state == Dali::ResponseState::RECEIVED)
        {
            return (int16_t)(resp.frame.data & 0xFF);
        }

        if(resp.state == Dali::ResponseState::NOT_REGISTERED)
        {
            logErrorP("Response not registered");
            return -1;
        }
    }
    return -1;
}

// DTR0 auto-increments, so it is only re-set after a missing answer
uint32_t DaliModule::readMemoryBank0(byte address, uint8_t start, uint8_t end, uint8_t *result, bool stopOnError)
{
    uint32_t readMask = 0;
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR1, 0);
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, start);
    for (uint8_t location = start; location <= end; location++)
    {
        int16_t resp = getInfo(address, Dali::Command::READ_MEMORY_LOCATION);
        if (resp < 0)
        {
            logErrorP("Dali Error (MEM): Code %i at location 0x%02X", resp, location);
            if (stopOnError)
                break;
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, location + 1);
            continue;
        }
        result[location - start] = (uint8_t)resp;
        readMask |= (1UL << (location - start));
    }
    return readMask;
}

void DaliModule::loopBusState()
{
    bool state = !digitalRead(REG1_APP_PIN7);
#ifdef INFO3_LED_PIN
    if (_lastBusState != state)
    {
        _lastBusState = state;

        if (state)
            openknx.ledFunctions.get(LED_FUNC_ID_DALI_BUSSTATE)->activity(daliActivity, true);
        else
            openknx.ledFunctions.get(LED_FUNC_ID_DALI_BUSSTATE)->off();
    }
#endif
    if (state != _daliBusStateToSet)
    {
        _daliBusStateToSet = state;
        _daliStateLast = millis();
        if (_daliStateLast == 0)
            _daliStateLast = 1;
    }
    else if (_daliStateLast != 0 && millis() - _daliStateLast > 1000)
    {
        _daliStateLast = 0;
        if (_daliBusState != _daliBusStateToSet)
        {
            _daliBusState = _daliBusStateToSet;
            if (_daliBusState)
                logInfoP("Dali Busspg. vorhanden");
            else
                logInfoP("Dali Busspg. nicht vorhanden");
        }
    }
}

bool DaliModule::getDaliBusState()
{
    return _daliBusState;
}

void DaliModule::showHelp()
{
    openknx.console.printHelpLine("scan", "Dali scan for EVGs");
    openknx.console.printHelpLine("arc", "Dali set Value for EVG, Group or Broadcast");
    openknx.console.printHelpLine("set", "Dali set EVG short address");
    openknx.console.printHelpLine("stepUp", "stepUp xyy => send x times StepUp to evg y");
    openknx.console.printHelpLine("stepDown", "stepDown xyy => send x times StepDown to evg y");
    openknx.console.printHelpLine("getLvl", "getLvl yy => get level of evg y");
    openknx.console.printHelpLine("getCol", "getCol yy [sel] => DT8 color query of evg y (diagnosis); sel = DTR0 selector, without: R/G/B/W report (233-236), actual (9-12), temporary (201-204)");
    openknx.console.printHelpLine("aastat", "aastat => RGBW: read the DT8 automatic activation (gear features/status) of all configured RGBW channels");
    openknx.console.printHelpLine("aaon", "aaon [yy] => RGBW: switch DT8 automatic activation on permanently (stored in the driver); without yy all configured RGBW channels");
    openknx.console.printHelpLine("aawin", "aawin nnn => RGBW collection window in ms, telegrams within it go out as one command (default 80, 0 = at once)");
}

bool DaliModule::processCommand(const std::string cmd, bool diagnoseKo)
{
    if (diagnoseKo)
        return false;

    std::size_t pos = cmd.find(' ');
    std::string command;
    std::string arg;
    bool hasArg = false;
    if (pos != -1)
    {
        command = cmd.substr(0, pos);
        arg = cmd.substr(pos + 1, cmd.length() - pos - 1);
        hasArg = true;
    }
    else
    {
        command = cmd;
    }

    if (command == "scan")
    {
        cmdHandleScan(hasArg, arg);
        return true;
    }
    if (command == "arc")
    {
        cmdHandleArc(hasArg, arg);
        return true;
    }
    if (command == "set")
    {
        cmdHandleSet(hasArg, arg);
        return true;
    }
    if (command == "stepUp")
    {
        cmdHandleStepUp(hasArg, arg);
        return true;
    }
    if (command == "stepDown")
    {
        cmdHandleStepDown(hasArg, arg);
        return true;
    }

    if (command == "aawin")
    {
        if (!hasArg || arg.empty() || arg.length() > 4 || arg.find_first_not_of("0123456789") != std::string::npos)
        {
            logErrorP("aawin nnn (ms, 0-1000, 0 = send at once), now %i", DaliChannel::rgbwWindowMs);
            return true;
        }
        int v = std::stoi(arg);
        if (v > 1000)
            v = 1000;
        DaliChannel::rgbwWindowMs = v;
        logInfoP("RGBW collection window = %i ms", v);
        return true;
    }

    if (command == "getLvl")
    {
        cmdHandleGetLvl(hasArg, arg);
        return true;
    }

    if (command == "getCol")
    {
        cmdHandleGetCol(hasArg, arg);
        return true;
    }

    if (command == "aastat")
    {
        cmdHandleAaStat();
        return true;
    }

    if (command == "aaon")
    {
        cmdHandleAaOn(hasArg, arg);
        return true;
    }

    return false;
}

void DaliModule::cmdHandleStepUp(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 3)
    {
        logErrorP("Argument is invalid!");
        logIndentUp();
        logErrorP("stepUp xyy");
        logErrorP("x =  Count how often to send");
        logErrorP("yy = Address of device (only short address)");
        logIndentDown();
        return;
    }
    uint8_t value = std::stoi(arg.substr(0, 1));
    uint8_t addr = std::stoi(arg.substr(1, 2));
    for (int i = 0; i < value; i++)
        daliMaster.sendCommand(addr, Dali::Command::STEP_UP);
}

void DaliModule::cmdHandleStepDown(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 3)
    {
        logErrorP("Argument is invalid!");
        logIndentUp();
        logErrorP("stepDown xyy");
        logErrorP("x =  Count how often to send");
        logErrorP("yy = Address of device (only short address)");
        logIndentDown();
        return;
    }
    uint8_t value = std::stoi(arg.substr(0, 1));
    uint8_t addr = std::stoi(arg.substr(1, 2));
    for (int i = 0; i < value; i++)
        daliMaster.sendCommand(addr, Dali::Command::STEP_DOWN);
}

void DaliModule::cmdHandleGetLvl(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 2)
    {
        logErrorP("Argument is invalid!");
        logIndentUp();
        logErrorP("getLvl yy");
        logErrorP("yy = Address of device (only short address)");
        logIndentDown();
        return;
    }
    uint8_t addr = std::stoi(arg);
    if (addr > 63)
    {
        logErrorP("Short Address is invalid!");
        return;
    }
    int16_t resp = getInfo(addr, Dali::Command::QUERY_ACTUAL_LEVEL);
    if (resp >= 0)
        logInfoP("EVG %i has level %i = %.2f %%", addr, resp, DaliHelper::arcToPercentFloat((uint8_t)resp));
    else if (resp == -1)
        logErrorP("EVG %i antwortet nicht", addr);
    else
        logErrorP("Fehler beim Auslesen %i", resp);
}

// Diagnosis for the color of a DT8 driver (RGBW restore at start): asks QUERY_COLOUR_TYPE_FEATURES,
// QUERY_COLOUR_STATUS and QUERY_COLOUR_VALUE (DTR0 = selector) and logs the raw answers. Changes nothing.
// QUERY_COLOUR_VALUE answers the high byte, the low byte is in DTR0 afterwards (DTR1 is logged as well).
void DaliModule::cmdHandleGetCol(bool hasArg, std::string arg)
{
    bool ok = hasArg && arg.length() >= 2 && std::isdigit((unsigned char)arg[0]) && std::isdigit((unsigned char)arg[1]);
    int sel = -1;
    if (ok && arg.length() > 2)
    {
        ok = arg.length() >= 4 && arg.length() <= 6 && arg[2] == ' ' && arg.find_first_not_of("0123456789", 3) == std::string::npos;
        if (ok)
            sel = std::stoi(arg.substr(3));
        if (ok && sel > 255)
            ok = false;
    }
    else if (ok && arg.length() != 2)
        ok = false;
    if (!ok)
    {
        logErrorP("Argument is invalid!");
        logIndentUp();
        logErrorP("getCol yy [sel]");
        logErrorP("yy  = Address of device (only short address)");
        logErrorP("sel = DTR0 selector 0-255 for QUERY_COLOUR_VALUE (default: 233-236 report, 9-12 actual, 201-204 temporary; each R,G,B,W)");
        logIndentDown();
        return;
    }
    uint8_t addr = std::stoi(arg.substr(0, 2));
    if (addr > 63)
    {
        logErrorP("Short Address is invalid!");
        return;
    }

    daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
    int16_t features = getInfo(addr, Dali::ExtendedCommandDT8::QUERY_COLOUR_TYPE_FEATURES);
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
    int16_t status = getInfo(addr, Dali::ExtendedCommandDT8::QUERY_COLOUR_STATUS);
    logInfoP("EVG %i color type features %i (0x%02X), color status %i (0x%02X)  [-1 = no answer]", addr, features, features & 0xFF, status, status & 0xFF);

    static const uint8_t defaults[] = {233, 234, 235, 236, 9, 10, 11, 12, 201, 202, 203, 204};
    const uint8_t count = sel >= 0 ? 1 : sizeof(defaults) / sizeof(defaults[0]);
    for (uint8_t i = 0; i < count; i++)
    {
        uint8_t s = sel >= 0 ? (uint8_t)sel : defaults[i];
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, s);
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
        int16_t high = getInfo(addr, Dali::ExtendedCommandDT8::QUERY_COLOUR_VALUE);
        int16_t dtr0 = getInfo(addr, Dali::Command::QUERY_DTR);
        int16_t dtr1 = getInfo(addr, Dali::Command::QUERY_DTR1);
        logInfoP("EVG %i color value sel %i: answer %i (0x%02X), DTR0 %i, DTR1 %i  [-1 = no answer]", addr, s, high, high & 0xFF, dtr0, dtr1);
    }
}

// DT8 "automatic activation" (gear features/status bit 0): a temporary color is taken over by the next arc power
// command (DAPC) without ACTIVATE. RGBW depends on it. Console only, never at start:
// "aastat" reads it from all configured RGBW channels, "aaon [yy]" switches it on permanently (stored in the driver).
int16_t DaliModule::rgbwQueryGearFeatures(uint8_t addr)
{
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
    return getInfo(addr, Dali::ExtendedCommandDT8::QUERY_GEAR_FEATURES);
}

void DaliModule::cmdHandleAaStat()
{
    uint8_t count = 0;
    for (int i = 0; i < ChannelCount; i++)
    {
        if (!channels[i].isConfigured() || !channels[i].isRgbw())
            continue;
        count++;
        int16_t f = rgbwQueryGearFeatures(i);
        if (f < 0)
            logErrorP("EVG %i: gear features/status no answer", i);
        else
            logInfoP("EVG %i: gear features/status 0x%02X, automatic activation %s", i, f & 0xFF, (f & 0x01) ? "ON" : "OFF");
    }
    if (count == 0)
        logInfoP("no configured RGBW channel");
}

void DaliModule::cmdHandleAaOn(bool hasArg, std::string arg)
{
    int target = -1; // -1 = all configured RGBW channels
    if (hasArg && !arg.empty())
    {
        if (arg.length() > 2 || arg.find_first_not_of("0123456789") != std::string::npos || std::stoi(arg) > 63)
        {
            logErrorP("aaon [yy]  (yy = short address 0-63, without = all configured RGBW channels)");
            return;
        }
        target = std::stoi(arg);
    }

    for (int i = 0; i < ChannelCount; i++)
    {
        if (target >= 0 ? i != target : (!channels[i].isConfigured() || !channels[i].isRgbw()))
            continue;

        int16_t before = rgbwQueryGearFeatures(i);
        if (before < 0)
        {
            logErrorP("EVG %i: no answer, skipped", i);
            continue;
        }
        if (before & 0x01)
        {
            logInfoP("EVG %i: automatic activation already ON (0x%02X)", i, before & 0xFF);
            continue;
        }

        // STORE GEAR FEATURES/STATUS is a configuration command: it has to be received twice within 100 ms, with no
        // other command in between (DTR0, ENABLE DT 8, command, command).
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, 0x01); // bit 0 = automatic activation
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
        daliMaster.sendCommand(i, Dali::ExtendedCommandDT8::STORE_GEAR_FEATURES);
        daliMaster.sendCommand(i, Dali::ExtendedCommandDT8::STORE_GEAR_FEATURES);
        int16_t after = rgbwQueryGearFeatures(i);
        bool on = after >= 0 && (after & 0x01);
        logInfoP("EVG %i: gear features/status now 0x%02X, automatic activation %s", i, after & 0xFF, on ? "ON" : "OFF");
        if (!on)
            logErrorP("EVG %i: automatic activation could not be switched on (driver may not support it)", i);
    }
}

void DaliModule::cmdHandleScan(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 4)
    {
        logErrorP("Argument is invalid!");
        logIndentUp();
        logErrorP("scan wxyz");
        logErrorP("w = 0 => all EVGs");
        logErrorP("    1 => only unaddressed");
        logErrorP("x = 0 => don't randomize");
        logErrorP("    1 => do randomize");
        logErrorP("y = 0 => don't delete shorts");
        logErrorP("    1 => delete all shortaddresses");
        logErrorP("z = 0 => don't assign address to unaddessed");
        logErrorP("    1 => assign address to unaddressed");
        logIndentDown();
        return;
    }
    logInfoP("Starting Scan manually");
    uint8_t resultLength = 254;
    uint8_t data[5] = {};
    uint8_t resultData[4] = {};
    data[1] = arg.at(0) == '1';
    data[2] = arg.at(1) == '1';
    data[3] = arg.at(2) == '1';
    data[4] = arg.at(3) == '1';

    funcHandleScan(data, resultData, resultLength);
}

void DaliModule::cmdHandleArc(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 6)
    {
        logErrorP("Argument is invalid! %i", arg.length());
        logIndentUp();
        logErrorP("arc XYYZZZ");
        logErrorP("X = B => Broadcast");
        logErrorP("    A => Short Address");
        logErrorP("    G => Group");
        logErrorP("Y = Address (00-63)");
        logErrorP("    Group   (00-15)");
        logErrorP("    Broadc. (00)");
        logErrorP("Z = Percent Value (000-100)");
        logIndentDown();
        return;
    }

    uint8_t value = std::stoi(arg.substr(3, 3));
    if (value > 100)
    {
        logErrorP("Value is invalid!");
        return;
    }
    value = DaliHelper::percentToArc(value);
    if (arg.at(0) == 'B')
    {
        logInfoP("Sending Arc %i to Broadcast", value);
        daliMaster.sendArc(BroadcastAddress, value, true);
    }
    else if (arg.at(0) == 'A')
    {
        uint8_t addr = std::stoi(arg.substr(1, 2));
        if (addr > 63)
        {
            logErrorP("Short Address is invalid!");
            return;
        }
        logInfoP("Sending Arc %i to EVG %i", value, addr);
        daliMaster.sendArc(addr, value);
    }
    else if (arg.at(0) == 'G')
    {
        uint8_t addr = std::stoi(arg.substr(1, 2));
        if (addr > 15)
        {
            logErrorP("Group is invalid!");
            return;
        }
        logInfoP("Sending Arc %i to Group %i", value, addr);
        daliMaster.sendArc(addr, value, true);
    }
    else
    {
        logErrorP("Argument X is invalid!");
    }
}

void DaliModule::cmdHandleSet(bool hasArg, std::string arg)
{
    if (!hasArg || arg.length() != 8)
    {
        logErrorP("Argument is invalid! %i", arg.length());
        logIndentUp();
        logErrorP("set XXXXXXYY");
        logErrorP("X = Long Address  (000000-ffffff)");
        logErrorP("Y = Short Address (00-63; 99=unaddressed)");
        logIndentDown();
        return;
    }

    uint8_t resultLength = 254;
    uint8_t data[5] = {};
    uint8_t resultData[4] = {};
    data[1] = std::stoi(arg.substr(6, 2));
    if (data[1] > 63 && data[1] != 99)
    {
        logErrorP("Short Address is invalid!");
        return;
    }
    data[2] = std::stoi(arg.substr(0, 2), nullptr, 16);
    data[3] = std::stoi(arg.substr(2, 2), nullptr, 16);
    data[4] = std::stoi(arg.substr(4, 2), nullptr, 16);

    funcHandleAssign(data, resultData, resultLength);
}

void DaliModule::processInputKo(GroupObject &ko)
{
    // logDebugP("Received Ko %i", ko.asap());
    if (!_addressing.isAddressingIdle() || _currentLockState)
        return;

    int koNum = ko.asap();
    if (processChannelKo(koNum, ko))
        return;
    if (processGroupKo(koNum, ko))
        return;
    if (processHclKo(koNum, ko))
        return;
    processGlobalKo(koNum, ko);
}

bool DaliModule::processChannelKo(int koNum, GroupObject &ko)
{
    if (koNum < DGW_KoOffset || koNum >= DGW_KoOffset + DGW_KoBlockSize * ChannelCount)
        return false;

    int index = floor((koNum - DGW_KoOffset) / DGW_KoBlockSize);
    // logDebugP("For Channel %i", index);
    channels[index].processInputKo(ko);
    return true;
}

bool DaliModule::processGroupKo(int koNum, GroupObject &ko)
{
    if (koNum < DGWG_KoOffset || koNum >= DGWG_KoOffset + DGWG_KoBlockSize * GroupCount)
        return false;

    int index = floor((koNum - DGWG_KoOffset) / DGWG_KoBlockSize);
    // logDebugP("For Group %i", index);
    // Group members are updated directly by the group channel (DaliChannel::setDimmState)
    groups[index].processInputKo(ko);
    return true;
}

bool DaliModule::processHclKo(int koNum, GroupObject &ko)
{
    if (koNum < DGWH_KoOffset || koNum >= DGWH_KoOffset + DGWH_KoBlockSize * HclCurveCount)
        return false;

    int index = floor((koNum - DGWH_KoOffset) / DGWH_KoBlockSize);
    int chanIndex = (koNum - DGWH_KoOffset) % DGWH_KoBlockSize;
    // logDebugP("For HCL %i - Ko %i", index, chanIndex);

    switch (chanIndex)
    {
    case DGWH_Kohcl_state:
    {
        uint16_t kelvin = ko.value(Dpt(7, 600));
        for (int i = 0; i < ChannelCount; i++)
            channels[i].setHcl(index, kelvin);
        for (int i = 0; i < GroupCount; i++)
            groups[i].setHcl(index, kelvin);
        break;
    }

    case DGWH_Kobri_state:
    {
        uint8_t brightness = ko.value(Dpt(5, 1));
        for (int i = 0; i < ChannelCount; i++)
            channels[i].setHcl(index, brightness);
        for (int i = 0; i < GroupCount; i++)
            groups[i].setHcl(index, brightness);
        break;
    }

    default:
        logDebugP("unhandled KO: %i", ko.asap());
    }
    return true;
}

void DaliModule::processGlobalKo(int koNum, GroupObject &ko)
{
    switch (koNum)
    {
        // broadcast switch
        case DGW_Kobroadcast_switch:
            koHandleSwitch(ko);
            break;

        // broadcast dimm absolute
        case DGW_Kobroadcast_dimm:
            koHandleDimm(ko);
            break;

        // broadcast RGBW (color + level in one command, the channels keep their state)
        case DGW_Kobroadcast_rgbw:
            koHandleBroadcastRgbw(ko);
            break;

        // Tag/Nacht Objekt
        case DGW_Kodaynight:
            koHandleDayNight(ko);
            break;

        // Set OnValue Day
        case DGW_KoonValue:
            koHandleOnValue(ko);
            break;

        case DGW_Koscenes:
            koHandleScene(ko);
            break;

        default:
            logDebugP("unhandled KO: %i", ko.asap());
            break;
    }
}

void DaliModule::koHandleSwitch(GroupObject &ko)
{
    bool value = ko.value(DPT_Switch);
    logDebugP("Broadcast Switch %i", value);
    if (value)
        broadcastOn();
    else
        broadcastOff();

    broadcastGroupState(value);
    logDebugP("Broadcast Switch set");
}

// Broadcast on: DAPC 254 to everybody, level only, no color: every RGBW lamp comes in
// the color stored in its driver. The states follow in broadcastGroupState.
void DaliModule::broadcastOn()
{
    rgbwCancelAll();
    daliMaster.sendArc(BroadcastAddress, 0xFE, true);
}

// Broadcast off: one DAPC 0 to everybody
void DaliModule::broadcastOff()
{
    rgbwCancelAll();
    daliMaster.sendArc(BroadcastAddress, 0x00, true);
}

// Broadcast RGBW (DPT 251.600): color and level to everybody in ONE command (temporary color + DAPC to the
// broadcast address). The level is the largest channel (like the slider mode), the color the mix of the channels.
// The color only reaches RGBW drivers (DT8 RGBWAF), the level reaches all drivers. Channels and groups keep their
// own stored state and no status is sent: the broadcast is a temporary state of the lamps.
// All channels 0 = DAPC 0 to everybody.
void DaliModule::koHandleBroadcastRgbw(GroupObject &ko)
{
    if (ko.valueSize() != RgbwHelper::DataLength)
    {
        logErrorP("Broadcast RGBW: unexpected object size %i", (int)ko.valueSize());
        return;
    }
    uint8_t color[4] = {0, 0, 0, 0};
    const uint8_t valid = RgbwHelper::decode(ko.valueRef(), color);
    if (valid == 0)
    {
        logDebugP("Broadcast RGBW: no valid channel in telegram, ignored");
        return;
    }
    rgbwCancelAll();
    if (RgbwHelper::isOff(color))
    {
        logDebugP("Broadcast RGBW: all channels 0 -> DAPC 0 to everybody");
        daliMaster.sendArc(BroadcastAddress, 0x00, true);
        return;
    }
    uint8_t mix[4];
    RgbwHelper::normalise(color, mix);
    uint8_t arc = DaliHelper::percentToArc(RgbwHelper::percentFromAmplitude(RgbwHelper::maxChannel(color)));
    if (arc == 0)
        arc = 1;
    logDebugP("Broadcast RGBW: %i %i %i %i -> mix %i %i %i %i, level %i (one fade)", color[0], color[1], color[2], color[3], mix[0], mix[1], mix[2], mix[3], arc);

    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, RgbwHelper::daliLevel(mix[0]));
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR1, RgbwHelper::daliLevel(mix[1]));
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR2, RgbwHelper::daliLevel(mix[2]));
    daliMaster.sendExtendedCommand(BroadcastAddress, 0x08, Dali::ExtendedCommandDT8::SET_TEMP_RGB_LEVEL, true);
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, RgbwHelper::daliLevel(mix[3]));
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR1, 255);
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR2, 255);
    daliMaster.sendExtendedCommand(BroadcastAddress, 0x08, Dali::ExtendedCommandDT8::SET_TEMP_WAF_LEVEL, true);
    daliMaster.sendArc(BroadcastAddress, arc, true); // activates the temporary color (automatic activation)
}

// A DALI scene changes levels (and colors) in the drivers: RGBW channels and groups drop a pending collection window
// and their level target
void DaliModule::rgbwCancelAll()
{
    for (int i = 0; i < ChannelCount; i++)
        if (channels[i].isConfigured() && channels[i].isRgbw())
            channels[i].rgbwCancel();
    for (int i = 0; i < GroupCount; i++)
        if (groups[i].isConfigured() && groups[i].isRgbw())
            groups[i].rgbwCancel();
}

void DaliModule::koHandleDimm(GroupObject &ko)
{
    // read the raw byte: Dpt(5, 1) rounds to whole percent
    uint8_t raw = ko.value(Dpt(5, 4));
    float percent = DaliHelper::dpt5ToPercent(raw);
    uint8_t value = DaliHelper::percentToArc(percent);
    logDebugP("Broadcast Dimm %.2f%% (arc %i)", percent, value);
    daliMaster.sendArc(BroadcastAddress, value, true);

    broadcastGroupState(value);
}

void DaliModule::koHandleDayNight(GroupObject &ko)
{
    bool value = ko.value(DPT_Switch);
    if (ParamDGW_daynight)
        value = !value;
    logDebugP("Broadcast Day/Night %i", value);

    setAllNightMode(value);
}

void DaliModule::koHandleOnValue(GroupObject &ko)
{
    // read the raw byte: Dpt(5, 1) rounds to whole percent
    uint8_t raw = ko.value(Dpt(5, 4));
    float percent = DaliHelper::dpt5ToPercent(raw);
    uint8_t value = DaliHelper::percentToArc(percent);
    logDebugP("KO OnValue: %.2f%% (arc %i)", percent, value);

    setAllOnValue(value);
}

void DaliModule::broadcastGroupState(bool value)
{
    for (int i = 0; i < ChannelCount; i++)
        if (channels[i].isConfigured())
            channels[i].setGroupState(DaliChannel::AllGroups, value);
    for (int i = 0; i < GroupCount; i++)
        if (groups[i].isConfigured())
            groups[i].setGroupState(DaliChannel::AllGroups, value);
}

void DaliModule::broadcastGroupState(uint8_t value)
{
    for (int i = 0; i < ChannelCount; i++)
        if (channels[i].isConfigured())
            channels[i].setGroupState(DaliChannel::AllGroups, value);
    for (int i = 0; i < GroupCount; i++)
        if (groups[i].isConfigured())
            groups[i].setGroupState(DaliChannel::AllGroups, value);
}

void DaliModule::setAllOnValue(uint8_t value)
{
    for (int i = 0; i < ChannelCount; i++)
        channels[i].setOnValue(value);
    for (int i = 0; i < GroupCount; i++)
        groups[i].setOnValue(value);
}

void DaliModule::setAllNightMode(bool value)
{
    for (int i = 0; i < ChannelCount; i++)
        channels[i].isNight = value;
    for (int i = 0; i < GroupCount; i++)
        groups[i].isNight = value;
}

void DaliModule::koHandleScene(GroupObject &ko)
{
    uint8_t knxSceneNumber = ko.value(DPT_SceneNumber);
    bool save = ko.value(DPT_SceneControl);
    logDebugP("KO Scene: %u, save: %u", knxSceneNumber, save);

    for (int i = 0; i < DGWS_CountNumber; i++)
    {
        uint8_t _channelIndex = i;
        uint8_t dest = ParamDGWS_type;
        if (dest == PT_scenetype_none)
            continue;
        if((ParamDGWS_numberKnx - 1) != knxSceneNumber)
            continue;

        logDebugP("Found scene number: %u, save: %u", i, save);
        rgbwCancelAll(); // a scene changes levels and colors in the drivers
        if (save && !ParamDGWS_save)
        {
            logDebugP("Save not allowed. Skip!");
            continue;
        }
        uint8_t daliScene = ParamDGWS_numberDali;
        uint8_t daliAddr = 0;
        bool isGroup = false;
        switch (dest)
        {
            case PT_scenetype_address:
            {
                daliAddr = ParamDGWS_address;
                logDebugP("send dali scene: %u to Address: %i", i, daliAddr);
                break;
            }
            case PT_scenetype_group:
            {
                daliAddr = ParamDGWS_group;
                logDebugP("send dali scene: %u to Group: %i", i, daliAddr);
                isGroup = true;
                break;
            }
            case PT_scenetype_broadcast:
            {
                daliAddr = 0xFF;
                isGroup = true;
                logDebugP("send dali scene: %u to Broadcast", i);
                break;
            }
            default:
                // this should not happen, because of the check above, but just in case
                logErrorP("Invalid scene type configuration. Skip! scene %u", i);
                continue;
        }
        if (save)
        {
            daliMaster.sendCommand(daliAddr, Dali::Command::ARC_TO_DTR, isGroup);
            daliMaster.sendCommand(daliAddr, Dali::Command::DTR_AS_SCENE | daliScene, isGroup);
        }
        else
        {
            daliMaster.sendCommand(daliAddr, Dali::Command::GO_TO_SCENE | daliScene, isGroup);
        }
    }
}

bool DaliModule::processFunctionProperty(uint8_t objectIndex, uint8_t propertyId, uint8_t length, uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    if (objectIndex != 160 || propertyId != 1)
        return false;

    switch (static_cast<FunctionId>(data[0]))
    {
    case FunctionId::ReadDeviceType:
        funcHandleType(data, resultData, resultLength);
        return true;

    case FunctionId::Scan:
        funcHandleScan(data, resultData, resultLength);
        return true;

    case FunctionId::AssignAddress:
        funcHandleAssign(data, resultData, resultLength);
        return true;

        // case FunctionId::Address:
        //     funcHandleAddress(data, resultData, resultLength);
        //     return true;

    case FunctionId::EvgWrite:
        funcHandleEvgWrite(data, resultData, resultLength);
        return true;

    case FunctionId::EvgRead:
        funcHandleEvgRead(data, resultData, resultLength);
        return true;

    case FunctionId::SetScene:
        funcHandleSetScene(data, resultData, resultLength);
        return true;

    case FunctionId::GetScene:
        funcHandleGetScene(data, resultData, resultLength);
        return true;

    case FunctionId::Identify:
        funcHandleIdentify(data, resultData, resultLength);
        return true;

    case FunctionId::ReadInfo:
        funcHandleReadInfo(data, resultData, resultLength);
        return true;

    case FunctionId::ReadGtin:
        funcHandleReadGtin(data, resultData, resultLength);
        return true;

    default:
        return false;
    }
}

void DaliModule::funcHandleType(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    int16_t resp = getInfo(data[1], Dali::Command::QUERY_DEVICE_TYPE);
    if (resp < 0)
    {
        logErrorP("Dali Error (DT): Code %i", resp);
        resultData[0] = 0x01;
        resultLength = 1;
        return;
    }
    logDebugP("Resp: %.2X", resp);

    uint8_t deviceType = resp;
    if (resp == 255) // means evg supports several devicetypes
    {
        while (true)
        {
            resp = getInfo(data[1], Dali::Command::QUERY_NEXT_DEVTYPE);
            if (resp < 0)
            {
                logErrorP("Dali Error (NDT): Code %i", resp);
                resultData[0] = 0x01;
                resultLength = 1;
                return;
            }
            logDebugP("Resp: %.2X", resp);
            if (resp == 254)
                break;
            else if (resp < 20)
                deviceType = resp;
        }
    }

    resultData[0] = 0x00;
    resultData[1] = deviceType;

    // The device type numbers defined in PT_deviceType_* and used in knxprod are all one higher than the types specified in Dali (62386-102 Annex B)
    if ((deviceType + 1) == PT_deviceType_DT8)
    {
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
        resp = getInfo(data[1], Dali::ExtendedCommandDT8::QUERY_COLOUR_TYPE_FEATURES);
        if (resp < 0)
        {
            logErrorP("Dali Error (CT): Code %i", resp);
            resultData[0] = 0x02;
            resultLength = 1;
            return;
        }
        resultData[2] = resp;
        resultLength = 3;
    }
    else
    {
        resultLength = 2;
    }
}

void DaliModule::funcHandleReadInfo(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    // Reads identity information from Memory Bank 0 (IEC 62386-102 section 9.10.6):
    // GTIN, firmware version, serial number (identification number), hardware version,
    // and the physical minimum arc-power level (QUERY_PHYS_MIN, raw arc value).
    // Note: DALI does not expose a manufacturer name, article number or device name as
    // readable text - only the numeric GTIN/serial/version
    uint8_t address = data[1];
    logInfoP("Reading device info for EVG %i", address);

    resultData[0] = 0x00;
    uint8_t errorByte = 0;

    // The 2014 edition of Part 102 provides a full serial number and hardware version;
    // the older 2009 edition (QUERY_VERSION == 1) only guarantees a 4 byte serial number
    // and defines everything from 0x0F onwards as manufacturer-specific.
    int16_t partVersion = getInfo(address, Dali::Command::QUERY_VERSION);
    resultData[MemoryBank0ResultOffset::PART102_VERSION] = (partVersion < 0) ? 0xFF : (uint8_t)partVersion;
    bool isLegacyBank0 = partVersion == 1;
    if (isLegacyBank0)
        errorByte |= InfoErrorBit::LEGACY_BANK0;

    for (uint8_t i = 0; i < MemoryBank0ResultOffset::BLOCK_LENGTH; i++)
        resultData[1 + i] = 0xFF;

    // Only read up to the last location the gear implements; reading beyond it gets no answer.
    // Legacy gear stores manufacturer-specific data after the 4 byte serial number, so skip that.
    uint32_t readMask = 0; // bit n set = location GTIN_START + n was read successfully
    uint8_t lastLocation;
    if (!readMemoryBank0(address, MemoryBank0Address::LAST_ACCESSIBLE_LOCATION, MemoryBank0Address::LAST_ACCESSIBLE_LOCATION, &lastLocation, true))
    {
        logErrorP("Dali Error (MEM): Memory Bank 0 not readable");
        errorByte |= InfoErrorBit::MEMORY_READ_FAILED;
    }
    else
    {
        uint8_t endLocation = isLegacyBank0 ? MemoryBank0Address::LEGACY_SERIAL_END : MemoryBank0Address::HW_VERSION_END;
        if (lastLocation < endLocation)
            endLocation = lastLocation;

        if (endLocation >= MemoryBank0Address::GTIN_START)
            readMask = readMemoryBank0(address, MemoryBank0Address::GTIN_START, endLocation, resultData + 1, false);
    }

    auto isFieldRead = [readMask](uint8_t start, uint8_t end) {
        for (uint8_t location = start; location <= end; location++)
            if (!(readMask & (1UL << (location - MemoryBank0Address::GTIN_START))))
                return false;
        return true;
    };

    if (!isFieldRead(MemoryBank0Address::GTIN_START, MemoryBank0Address::GTIN_END))
        errorByte |= InfoErrorBit::GTIN_UNAVAILABLE;
    if (!isFieldRead(MemoryBank0Address::FW_VERSION_START, MemoryBank0Address::FW_VERSION_END))
        errorByte |= InfoErrorBit::FW_VERSION_UNAVAILABLE;
    if (!isFieldRead(MemoryBank0Address::SERIAL_START, isLegacyBank0 ? MemoryBank0Address::LEGACY_SERIAL_END : MemoryBank0Address::SERIAL_END))
        errorByte |= InfoErrorBit::SERIAL_UNAVAILABLE;
    if (isLegacyBank0 || !isFieldRead(MemoryBank0Address::HW_VERSION_START, MemoryBank0Address::HW_VERSION_END))
        errorByte |= InfoErrorBit::HW_VERSION_UNAVAILABLE;

    int16_t physMinResp = getInfo(address, Dali::Command::QUERY_PHYS_MIN);
    if (physMinResp < 0)
    {
        logErrorP("Dali Error (PHYSMIN): Code %i", physMinResp);
        resultData[MemoryBank0ResultOffset::PHYS_MIN_LEVEL] = 0xFF;
        errorByte |= InfoErrorBit::PHYS_MIN_FAILED;
    }
    else
    {
        resultData[MemoryBank0ResultOffset::PHYS_MIN_LEVEL] = (uint8_t)physMinResp;
    }

    resultData[MemoryBank0ResultOffset::ERROR] = errorByte;
    resultLength = MemoryBank0ResultOffset::ERROR + 1;
}

// Lightweight variant of funcHandleReadInfo for the scan: only the GTIN (vendor)
void DaliModule::funcHandleReadGtin(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    constexpr uint8_t gtinLength = MemoryBank0Address::GTIN_END - MemoryBank0Address::GTIN_START + 1;
    constexpr uint32_t fullMask = (1UL << gtinLength) - 1;

    uint32_t readMask = readMemoryBank0(data[1], MemoryBank0Address::GTIN_START, MemoryBank0Address::GTIN_END, resultData + 1, true);

    resultData[0] = 0x00;
    resultData[1 + gtinLength] = (readMask == fullMask) ? 0 : InfoErrorBit::GTIN_UNAVAILABLE;
    resultLength = gtinLength + 2;
}

void DaliModule::funcHandleScan(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    logInfoP("Starting Scan %i %i %i %i", data[1], data[2], data[3], data[4]);

    _addressing.startScan(data[1] == 1, data[2] == 1, data[3] == 1, data[4] == 1);

    resultLength = 0;
}

void DaliModule::funcHandleAssign(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    logInfoP("Starting assigning address");

    uint32_t longAddress = (data[2] << 16) | (data[3] << 8) | data[4];
    logInfoP("Long  Addr %X", longAddress);

    uint8_t shortAddress = data[1];
    if (shortAddress == 99)
    {
        shortAddress = 255;
        logInfoP("Removing Short Addr");
    }
    else
    {
        logInfoP("Short Addr %i", shortAddress);
    }

    _addressing.startAssign(longAddress, shortAddress);
    resultLength = 0;
}

void DaliModule::writeEvgDtrByte(uint8_t address, uint8_t value, uint8_t command)
{
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, value);
    daliMaster.sendCommand(address, command);
}

void DaliModule::funcHandleEvgWrite(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    // Index == raw 4-bit DALI fade time / fade rate value, text is only used for logging.
    static constexpr const char *const FadeTimeLabels[16] = {
        "inactive", "0.7s", "1.0s", "1.4s", "2.0s", "2.8s", "4.0s", "5.7s",
        "8.0s", "11.3s", "16.0s", "22.6s", "32.0s", "45.3s", "64.0s", "90.5s"};
    static constexpr const char *const FadeRateLabels[16] = {
        "unknown", "358 steps/s", "253 steps/s", "179 steps/s", "127 steps/s",
        "89.4 steps/s", "63.3 steps/s", "44.7 steps/s", "31.6 steps/s",
        "22.4 steps/s", "15.8 steps/s", "11.2 steps/s", "7.9 steps/s",
        "5.6 steps/s", "4.0 steps/s", "2.8 steps/s"};

    uint8_t address = data[1];
    DaliChannel &channel = channels[address];
    logInfoP("Starting setting up EVG %i", address);
    logIndentUp();

    uint16_t tempValue = 0;
    popWord(tempValue, data + 2);
    uint8_t minArc = DaliHelper::percentToArc(ColorHelper::getFloat(tempValue) * 100);
    logDebugP("set min %3.2f%%", ColorHelper::getFloat(tempValue) * 100);
    writeEvgDtrByte(address, minArc, Dali::Command::DTR_AS_MIN);
    channel.setMinArc(minArc);

    popWord(tempValue, data + 4);
    uint8_t maxArc = DaliHelper::percentToArc(ColorHelper::getFloat(tempValue) * 100);
    logDebugP("set max %3.2f%%", ColorHelper::getFloat(tempValue) * 100);
    writeEvgDtrByte(address, maxArc, Dali::Command::DTR_AS_MAX);
    channel.setMaxArc(maxArc);

    popWord(tempValue, data + 6);
    uint8_t powerArc = (tempValue == DisabledDptValue) ? 255 : DaliHelper::percentToArc(ColorHelper::getFloat(tempValue) * 100);
    if (tempValue == DisabledDptValue)
        logDebugP("set power disabled");
    else
        logDebugP("set power %3.2f", ColorHelper::getFloat(tempValue) * 100);
    writeEvgDtrByte(address, powerArc, Dali::Command::DTR_AS_POWER_ON);

    popWord(tempValue, data + 8);
    uint8_t failArc = (tempValue == DisabledDptValue) ? 255 : DaliHelper::percentToArc(ColorHelper::getFloat(tempValue) * 100);
    if (tempValue == DisabledDptValue)
        logDebugP("set fail disabled");
    else
        logDebugP("set fail %3.2f", ColorHelper::getFloat(tempValue) * 100);
    writeEvgDtrByte(address, failArc, Dali::Command::DTR_AS_FAIL);

    // TODO maybe add a function for setting things from dtr
    uint8_t fadeTimeIndex = (data[10] >> 4) & 0xF;
    logDebugP("set fade time %s", FadeTimeLabels[fadeTimeIndex]);
    writeEvgDtrByte(address, fadeTimeIndex, Dali::Command::DTR_AS_FADE_TIME);

    uint8_t fadeRateIndex = data[10] & 0xF;
    logDebugP("set fade rate %s", FadeRateLabels[fadeRateIndex]);
    writeEvgDtrByte(address, fadeRateIndex, Dali::Command::DTR_AS_FADE_RATE);

    writeDimmingCurve(address, data[11]);

    uint16_t groupBits = data[12];
    groupBits |= data[13] << 8;
    channels[address].setGroups(groupBits, this->groups);

    for (int i = 0; i < GroupCount; i++)
    {
        if ((groupBits >> i) & 0x1)
        {
            logDebugP("add to Group %i", i);
            daliMaster.sendCommand(address, Dali::Command::ADD_TO_GROUP | i);
        }
        else
        {
            logDebugP("remove from Group %i", i);
            daliMaster.sendCommand(address, Dali::Command::REMOVE_FROM_GROUP | i);
        }
    }
    logIndentDown();

    resultLength = 0;
}

uint8_t DaliModule::readEvgLevel(uint8_t address, uint8_t command, const char *label, uint8_t errorBit, uint8_t &errorByte)
{
    int16_t resp = getInfo(address, command);
    if (resp < 0)
    {
        logErrorP("Dali Error (%s): Code %i", label, resp);
        errorByte |= errorBit;
        resp = 0xFF;
    }
    logDebugP("%s: %.2X / %.2f", label, resp, DaliHelper::arcToPercentFloat(resp));
    return (uint8_t)resp;
}

uint8_t DaliModule::readEvgRaw(uint8_t address, uint8_t command, const char *label, uint8_t errorBit, uint8_t errorFallback, uint8_t &errorByte)
{
    int16_t resp = getInfo(address, command);
    if (resp < 0)
    {
        logErrorP("Dali Error (%s): Code %i", label, resp);
        errorByte |= errorBit;
        resp = errorFallback;
    }
    logDebugP("%s: %.2X", label, resp);
    return (uint8_t)resp;
}

uint8_t DaliModule::readDimmingCurve(uint8_t address, uint8_t &errorByte)
{
    // Dimming curve selection is part of the LED module extended command set (IEC 62386-207),
    // so gear that isn't a plain LED module (e.g. fluorescent, HID) will simply not respond here.
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, LedModuleDeviceType);
    int16_t resp = getInfo(address, (uint8_t)Dali::ExtendedCommandDT6::QUERY_DIMMING_CURVE);
    if (resp < 0)
    {
        logDebugP("DIMMCURVE: not supported by this gear");
        errorByte |= EvgReadErrorBit::DIMM_CURVE;
        return DimmingCurveUnsupported;
    }
    logDebugP("DIMMCURVE: %.2X", resp);
    return (uint8_t)resp;
}

void DaliModule::writeDimmingCurve(uint8_t address, uint8_t curve)
{
    if (curve == DimmingCurveUnsupported)
        return;

    logDebugP("set dimming curve %s", curve == 0 ? "logarithmic" : "linear");
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, curve);
    // IEC 62386-102/-207: config command, must be sent twice within 100 ms
    daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, LedModuleDeviceType);
    daliMaster.sendCommand(address, (uint8_t)Dali::ExtendedCommandDT6::SELECT_DIMMING_CURVE);
    daliMaster.sendCommand(address, (uint8_t)Dali::ExtendedCommandDT6::SELECT_DIMMING_CURVE);
}

void DaliModule::funcHandleEvgRead(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    logInfoP("Starting reading EVG settings");

    uint8_t address = data[1];
    resultData[0] = 0x00;

    uint8_t errorByte = 0;

    resultData[1] = readEvgLevel(address, Dali::Command::QUERY_MIN_LEVEL, "MIN", EvgReadErrorBit::MIN, errorByte);
    resultData[2] = readEvgLevel(address, Dali::Command::QUERY_MAX_LEVEL, "MAX", EvgReadErrorBit::MAX, errorByte);
    resultData[3] = readEvgLevel(address, Dali::Command::QUERY_POWER_ON_LEVEL, "POWER", EvgReadErrorBit::POWER, errorByte);
    resultData[4] = readEvgLevel(address, Dali::Command::QUERY_FAIL_LEVEL, "FAILURE", EvgReadErrorBit::FAILURE, errorByte);
    resultData[5] = readEvgRaw(address, Dali::Command::QUERY_FADE_SPEEDS, "FAID", EvgReadErrorBit::FADE, 0xFF, errorByte);

    resultData[6] = readDimmingCurve(address, errorByte);

    resultData[7] = readEvgRaw(address, Dali::Command::QUERY_GROUPS_0_7, "GROUPS0-7", EvgReadErrorBit::GROUPS_LOW, 0, errorByte);
    resultData[8] = readEvgRaw(address, Dali::Command::QUERY_GROUPS_8_15, "GROUPS8-15", EvgReadErrorBit::GROUPS_HIGH, 0, errorByte);

    resultData[9] = errorByte;
    resultLength = 10;
}

void DaliModule::funcHandleSetScene(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    /*
    data = [
        12,
        context.Channel,
        0, //scene number
        0, //enabled
        parseInt(device.getParameterByName("deviceType").value),
        parseInt(device.getParameterByName("colorType").value),
        0, value 0-100; 255=disabled
        0, r / tw
        0, g / tw
        0  b
    ];
    */
    uint8_t addr = data[1] & 0b111111;

    // scene is enabled
    if (data[3])
    {
        logDebugP("Scene %i bri %i", data[2], data[6]);
        logIndentUp();

        // deviceType is Color
        if (data[4] == PT_deviceType_DT8)
        {
            // colorType is TunableWhite
            if (data[5] == PT_colorType_TW)
            {
                uint16_t kelvin;
                popWord(kelvin, data + 8);
                logDebugP("Temp %i", kelvin);
                uint16_t mirek = 1000000.0 / kelvin;
                logDebugP("mirek %i", mirek);
                daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, mirek & 0xFF);
                daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR1, (mirek >> 8) & 0xFF);
                daliMaster.sendExtendedCommand(addr, 0x08, Dali::ExtendedCommandDT8::SET_TEMP_COLOUR_TEMPERATURE);
            }
            else
            { // it is RGB
                daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, data[8]);
                daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR1, data[9]);
                daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR2, data[10]);
                daliMaster.sendExtendedCommand(addr, 0x08, Dali::ExtendedCommandDT8::SET_TEMP_RGB_LEVEL);
                logDebugP("RGB %.2X%.2X%.2X", data[8], data[9], data[10]);
            }
        }

        uint16_t tempValue = 0;
        popWord(tempValue, data + 6);
        if (tempValue == DisabledDptValue)
            logDebugP("bri disabled");
        else
            logDebugP("bri %.2f%%", ColorHelper::getFloat(tempValue) * 100);

        daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, (tempValue == DisabledDptValue) ? 255 : DaliHelper::percentToArc(ColorHelper::getFloat(tempValue) * 100));
        daliMaster.sendCommand(addr, Dali::Command::DTR_AS_SCENE | data[2]);
        logIndentDown();
    }
    else
    {
        daliMaster.sendCommand(addr, Dali::Command::REMOVE_FROM_SCENE | data[2]);
        logDebugP("Scene %i disabled", data[2]);
    }

    resultLength = 0;
}

void DaliModule::funcHandleGetScene(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    /*
    data = [
        13,
        context.Channel,
        0, //scene number
        parseInt(device.getParameterByName("deviceType").value),
        parseInt(device.getParameterByName("colorType").value)
    ];
    */
    logDebugP("Scene %i", data[2]);
    uint8_t value = getInfo(data[1], Dali::Command::QUERY_SCENE_LEVEL | data[2]);
    logDebugP("Value %i", value);

    resultData[0] = value;

    if (value != 0xFF && data[3] == PT_deviceType_DT8)
    {
        // colorType is TunableWhite
        if (data[4] == PT_colorType_TW)
        {
            resultLength = 3;
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, 0xE2);
            // TODO rework to use getExtendedInfo ore something
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
            uint16_t mirek = getInfo(data[1], Dali::ExtendedCommandDT8::QUERY_COLOUR_VALUE) << 8;
            mirek |= getInfo(data[1], Dali::Command::QUERY_DTR);
            logDebugP("mirek %i", mirek);

            uint16_t kelvin = 1000000.0 / mirek;

            resultData[1] = (kelvin >> 8) & 0xFF;
            resultData[2] = kelvin & 0xFF;
            logDebugP("Scene %i: %.1f%% TEMP=%iK", data[2], DaliHelper::arcToPercentFloat(value), kelvin);
        }
        else
        { // it is RGB
            resultLength = 4;
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, 0xE9);
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
            uint8_t colorVal = getInfo(data[1], Dali::ExtendedCommandDT8::QUERY_COLOUR_VALUE); // TODO this works?
            resultData[1] = colorVal;
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, 0xEA);
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
            colorVal = getInfo(data[1], Dali::ExtendedCommandDT8::QUERY_COLOUR_VALUE);
            resultData[2] = colorVal;
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::SET_DTR, 0xEB);
            daliMaster.sendSpecialCommand(Dali::SpecialCommand::ENABLE_DT, 0x08);
            colorVal = getInfo(data[1], Dali::ExtendedCommandDT8::QUERY_COLOUR_VALUE);
            resultData[3] = colorVal;
            logDebugP("Scene %i: %.1f%% RGB=%.2X%.2X%.2X", data[2], DaliHelper::arcToPercentFloat(value), resultData[1], resultData[2], resultData[3]);
        }
    }
    else
    {
        resultLength = 1;
        logDebugP("Scene %i: %.1f%%", data[2], DaliHelper::arcToPercentFloat(value));
    }
}

void DaliModule::funcHandleIdentify(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    bool isGroupAddress = data[2] == 1;
    uint8_t address = data[1];
    bool isStopCommand = data[3];
    logDebugP("Got identify for %s: %u. Stop: %u", isGroupAddress ? "group" : "address", address, isStopCommand);
    
    if (isStopCommand)
    {
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::TERMINATE, 0);
        daliMaster.sendCommand(BroadcastAddress, Dali::Command::OFF, true);
    }
    else
    {
        daliMaster.sendSpecialCommand(Dali::SpecialCommand::INITIALISE, 0);
        daliMaster.sendCommand(BroadcastAddress, Dali::Command::OFF, true);
        daliMaster.sendCommand(address, Dali::Command::RECALL_MAX, isGroupAddress);
    }
    resultLength = 0;
}

bool DaliModule::processFunctionPropertyState(uint8_t objectIndex, uint8_t propertyId, uint8_t length, uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    if (objectIndex != 160 || propertyId != 1)
        return false;

    switch (data[0])
    {
    case 3:
    case 5:
        stateHandleScanAndAddress(data, resultData, resultLength);
        return true;

    case 4:
        stateHandleAssign(data, resultData, resultLength);
        return true;

    case 7:
        stateHandleFoundEVGs(data, resultData, resultLength);
        return true;
    }
    return false;
}

void DaliModule::stateHandleAssign(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    resultData[0] = (uint8_t)_addressing.isAddressingIdle(); // ? AssigningState::Success : AssigningState::Working);
    resultData[1] = (uint8_t)_addressing.assignResponse();
    resultLength = 2;
}

void DaliModule::stateHandleScanAndAddress(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    resultData[0] = _addressing.isAddressingIdle();
    if (data[0] == 3)
    {
        resultData[1] = _addressing.foundCount();
        resultLength = 2;
    }
    else
    {
        resultLength = 1;
    }
}

void DaliModule::stateHandleFoundEVGs(uint8_t *data, uint8_t *resultData, uint8_t &resultLength)
{
    if (data[1] == 254)
    {
        // delete[] ballasts;
        // delete[] addresses;
        resultLength = 0;
        _addressing.resetToIdle();
        // _assState = AssigningState::None;
        return;
    }

    resultData[0] = data[1] < _addressing.foundCount();
    if (data[1] < _addressing.foundCount())
    {
        const Ballast &foundBallast = _addressing.ballast(data[1]);
        resultData[1] = foundBallast.high;
        resultData[2] = foundBallast.middle;
        resultData[3] = foundBallast.low;
        resultData[4] = foundBallast.address;
        resultLength = 5;
    }
    else
    {
        resultLength = 1;
    }
}

DaliModule openknxDaliModule;