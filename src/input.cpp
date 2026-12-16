#include "latency_vita.h"
#include "input.h"
#include "proto.h"

#include <algorithm>
#include <cmath>
#include <psp2/ctrl.h>
#include <psp2/touch.h>

namespace vl {

enum : uint32_t {
	kUp = 0x0001,
	kDown = 0x0002,
	kLeft = 0x0004,
	kRight = 0x0008,
	kStart = 0x0010,
	kBack = 0x0020,
	kL3 = 0x0040,
	kR3 = 0x0080,
	kA = 0x1000,
	kB = 0x2000,
	kX = 0x4000,
	kY = 0x8000,
	kTouchpad = 0x10000,
};

static const int kFrontW = 1920, kFrontH = 1088;
static const int kRearW = 1920, kRearH = 890;

void GamepadInput::init() {
	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
	sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
	sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
}

PadState GamepadInput::read(uint32_t &rawButtons, bool shooter) {
	SceCtrlData pad{};
	const auto vlPollStart=VL_LAT_NOW();
	const auto vlPollResult=sceCtrlPeekBufferPositive(0, &pad, 1);
	VL_LAT_RECORD(InputPoll,VL_LAT_ELAPSED(vlPollStart,VL_LAT_NOW()));
	if(vlPollResult<=0){rawButtons=0;return PadState{};}
	rawButtons = pad.buttons;

	PadState s;
	uint32_t b = pad.buttons;
	if (b & SCE_CTRL_UP) s.buttons |= kUp;
	if (b & SCE_CTRL_DOWN) s.buttons |= kDown;
	if (b & SCE_CTRL_LEFT) s.buttons |= kLeft;
	if (b & SCE_CTRL_RIGHT) s.buttons |= kRight;
	if (b & SCE_CTRL_START) s.buttons |= kStart;
	if (b & SCE_CTRL_SELECT) s.buttons |= kBack;
	if (b & SCE_CTRL_LTRIGGER) s.buttons |= kL1;
	if (b & SCE_CTRL_RTRIGGER) s.buttons |= kR1;
	if (b & SCE_CTRL_CROSS) s.buttons |= kA;
	if (b & SCE_CTRL_CIRCLE) s.buttons |= kB;
	if (b & SCE_CTRL_SQUARE) s.buttons |= kX;
	if (b & SCE_CTRL_TRIANGLE) s.buttons |= kY;

	s.lx = mAxes.get(pad.lx, false);
	s.ly = mAxes.get(pad.ly, true);
	s.rx = mAxes.get(pad.rx, false);
	s.ry = mAxes.get(pad.ry, true);

	if (mCfg.rearTouchTriggers) {
		SceTouchData touch{};
		sceTouchPeek(SCE_TOUCH_PORT_BACK, &touch, 1);
		for (unsigned i = 0; i < touch.reportNum; i++) {
			int x = touch.report[i].x, y = touch.report[i].y;
			bool left = x < kRearW / 2;
			bool upper = y < kRearH / 2;
			if (upper) {
				if (left) s.leftTrigger = 255;
				else s.rightTrigger = 255;
			} else {
				s.buttons |= left ? kL3 : kR3;
			}
		}
	}
	if (mCfg.frontTouchSelect) {
		SceTouchData touch{};
		sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1);
		for (unsigned i = 0; i < touch.reportNum; i++) {
			int x = touch.report[i].x, y = touch.report[i].y;
			if (y < kFrontH / 4 && x < kFrontW / 4)
				s.buttons |= kBack;
			else if (y < kFrontH / 4 && x > kFrontW * 3 / 4)
				s.buttons |= kTouchpad;
		}
	}
	return applyShoulderMapping(s, shooter);
}


}
