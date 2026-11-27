#pragma once

#include "OpenKNX.h"
#include "Dali/Master.h"
#include "Dali/Commands.h"
#include "colorhelper.h"
#include "DaliHelper.h"
#include "DaliConstants.h"

#define DimmInterval 200
// RGBW collection window (ms): telegrams that arrive within this time (Home Assistant: color and brightness ~20 ms
// apart) are merged into one DALI command (temporary color + DAPC = one fade). Every RGBW command goes through the
// window, also a color to a switched-off channel. 0 = send at once. Changeable at runtime: console command "aawin".
#define RgbwWindowMs 80
#define DimmStatusInterval 500

class DaliChannel : public OpenKNX::Channel
{
	public:
		// RGBW: collection window (console "aawin")
		static inline uint16_t rgbwWindowMs = RgbwWindowMs;
        static constexpr uint16_t AllGroups = DaliConstants::AllGroups;

        DaliChannel(Dali::Master &master);
        ~DaliChannel();

		void loop() override;
		void loop1();

		// RGBW (DPT 251.600), see the concept comment in DaliChannel.cpp
		bool isRgbw();
		void rgbwOff();
		void rgbwCancel();

		void setup() override;
		void processInputKo(GroupObject &ko) override;
		const bool isConfigured();
		const bool isGroup();
		bool hasError();

		void init(uint8_t channelIndex, bool isGroup);
		void setOnValue(uint8_t value);
		void setGroups(uint16_t groupBits, DaliChannel* groups);
		void setMembers(DaliChannel* channels);
		void setDimmRef(uint8_t ref);
		void setGroupState(uint16_t group, bool state);
		void setGroupState(uint16_t group, uint8_t value);
		void setMinArc(uint8_t max);
		void setMaxArc(uint8_t max);
		void setHcl(uint8_t curve, uint16_t temp);
		void setHcl(uint8_t curve, uint8_t bri);
		uint8_t getMin();
		uint8_t getMax();
		uint16_t getGroups();

		bool isNight = false;
		const std::string name() override;
		// void writeFlash() override;
		// void readFlash(const uint8_t* data, const uint16_t size) override;
		// uint16_t flashSize() override;

	private:
        static constexpr uint8_t ChannelCount = DaliConstants::ChannelCount;
        static constexpr uint8_t GroupCount = DaliConstants::GroupCount;
        static constexpr uint8_t HclDisabled = 255;
        static constexpr uint8_t NoDimmReference = 255;
        static constexpr uint8_t DaliMask = 255;

        enum class DimmDirection : uint8_t {
			Down,
			Up,
			None
		};
		enum class DimmType : uint8_t {
			Brigthness,
			Color
		};
		enum class ColorChannel : uint8_t {
			Red = 0,
			Green = 1,
			Blue = 2
		};

		Dali::Master &daliMaster;

		//Relative dimming
		DimmDirection _dimmDirection = DimmDirection::None;
		uint8_t _dimmStep = 0;
		unsigned long _dimmLast = 0;
		unsigned long _dimmLastStatus = 0;
		uint8_t *currentDimmValue = &currentStep;
		DimmType currentDimmType = DimmType::Brigthness;
		uint8_t _dimmStatusInterval = 0;
		uint8_t _dimmReferenceAddress = NoDimmReference;
		static constexpr uint8_t DimmStallLimit = 3; // equal level answers in a row = limit reached
		uint8_t _dimmLastLevel = DaliMask;
		uint8_t _dimmStallCount = 0;
		bool _dimmFinalQuery = false; // query the real level after dimming stopped
		//Staircase light
		unsigned long startTime = 0;
		uint interval = 0;
		//Initial values
		uint8_t _min = 0;
		uint8_t _max = 0;
		uint8_t _onDay = 100;
		uint8_t _onNight = 10;
		bool _isStaircase = false;
		bool _isGroup = false;
		bool _isConfigured = false;
		//HCL
		uint8_t _hclCurve = HclDisabled;
		uint16_t _hclCurrentTemp = 0;
		uint8_t _hclCurrentBri = 0;
		bool _hclIsAlsoOn = false;
		bool _hclIsAutoMode = true;
		bool _hclLastState = true; //TODO remove
		//Reading EVG error state
		bool _getError = false;
		bool _errorState = false;
		uint32_t _errorResp = 0;
		unsigned long _lastError = 40000;
		//Current state
		bool currentState = false;
		//Current brightness
		uint8_t currentStep = 0;
		//Current lock state
		bool currentIsLocked = false;
		//Current color (R, G, B, W). With xyY the 4 bytes are used as two 16 bit values.
		uint8_t currentColor[4] = {0, 0, 0, 0};

		//Querying current state
		uint32_t _queryId = 0;
		bool _discardQuery = false;
		uint16_t _queryInterval = 0;
		unsigned long _lastValueQuery = 0;

		// RGBW collection window: newest requested level (0 = none), color changed, request came while off
		bool _winPending = false;
		unsigned long _winAt = 0;
		uint8_t _winLevel = 0;
		bool _winColor = false;
		bool _winFromOff = false;
		void rgbwRequestLevel(uint8_t arc);
		void rgbwRequestColor();
		void rgbwStartWindow();
		void rgbwFlush();
		void loopRgbwWindow();
		// Sends the stored state as one command: on = temporary color + DAPC (stored level), off = temporary
		// color + DAPC 0 (the color fades in unseen while the lamp goes out)
		void rgbwSendState();
		uint8_t rgbwStoredLevel();
		uint8_t rgbwOnValue();
		// Lock of an RGBW channel or group (lock errors of the original code corrected) and "restore on unlock"
		bool rgbwRestoreOnUnlock();
		void rgbwLock();
		void rgbwUnlock();
		uint8_t rgbwLockArc(uint8_t behave, uint8_t percentValue);

		// RGBW brightness from the color value ("slider" mode, parameter rgbwBri): the largest channel of the RGBW
		// value is the brightness (255 = 100 %), the ratio of the channels is the color mix. The driver ignores
		// the amplitude of color values (it normalises), so the level is sent as an own level command and the
		// color as normalised mix (_mix, largest channel 255). The color status shows mix x level.
		uint8_t _mix[4] = {0, 0, 0, 0};
		bool rgbwSliderMode();
		uint8_t rgbwArcFromColor();
		void rgbwSliderStatus(uint8_t arc);

		//Turn-on with last value
		// DALI arc values (not percent): 100 % and 10 % until the first level is known
		uint8_t _lastDayValue = DaliHelper::percentToArc((uint8_t)100);
		uint8_t _lastNightValue = DaliHelper::percentToArc((uint8_t)10);

		//Group membership
		uint16_t _groups = 0;
		//Only set for groups: all short address channels, to propagate the group state to its members
		DaliChannel* _members = nullptr;

		void loopError();
		void loopDimming();
		void stepDimmColor();
		void handleDimmLevel(uint8_t level);
		void stopDimming();
		void loopStaircase();
		void loopQueryLevel();
		uint16_t calcKoNumber(int asap);
		void setSwitchState(bool value, bool isSwitchCommand = true);
		void setDimmState(uint8_t value, bool isDimmCommand = true, bool isLastCommand = false);
		void applyLevel(uint8_t arc);
		void syncCurrentState(bool on);
		bool useHclBrightness();
		bool useHclTemperature();
		void updateCurrentDimmValue();
		void sendColor(bool activate = true); // activate = false: RGBW only, temporary color without ACTIVATE
		void sendColorAsRGB(uint8_t r, uint8_t g, uint8_t b);
		void sendColorAsRGBW(uint8_t r, uint8_t g, uint8_t b, uint8_t w, bool activate = true);
		void sendRgbwState();
		void sendColorAsXY(uint8_t r, uint8_t g, uint8_t b);
		void sendKoStateOnChange(uint16_t koNr, const KNXValue &value, const Dpt &type);
		void setTemperature(uint16_t value);
		void setBrightness(uint8_t value);
		bool isDimmOnLocked();
		bool isDimmOffLocked();
		void queryActualLevel();
		
		void koHandleSwitch(GroupObject &ko);
		void koHandleDimmRel(GroupObject &ko);
		void koHandleDimmAbs(GroupObject &ko);
		void koHandleLock(GroupObject & ko);
		void koHandleColor(GroupObject &ko);
		void handleColorHSV(GroupObject &ko);
		void handleColorRGB(GroupObject &ko);
		void handleColorTW(GroupObject &ko);
		void handleColorXYY(GroupObject &ko);
		void handleColorRGBW(GroupObject &ko, bool storeOnly = false); // storeOnly: locked, restore on unlock
		void koHandleColorRel(GroupObject &ko, ColorChannel channel);
		void koHandleColorAbs(GroupObject &ko, ColorChannel channel);
		void koHandleHclCurve(GroupObject &ko);
		void koHandleScene(GroupObject &ko);

		void handleSwitchNormal(GroupObject &ko);
		void handleSwitchStaircase(GroupObject &ko);
};