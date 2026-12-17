#include <algorithm>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>

#include "Systems/Axes/Axes.hpp"
#include "RC.hpp"

namespace pizda {
	void Axes::setup() {
		auto& rc = RC::getInstance();
		
		_leverLeft.setup(
			Config::axes::leverLeft::pin,
			Config::axes::leverLeft::invertInput,
			&rc.getSettings().axes.leverLeft
		);

		_leverRight.setup(
			Config::axes::leverRight::pin,
			Config::axes::leverRight::invertInput,
			&rc.getSettings().axes.leverRight
		);

		_joystickHorizontal.setup(
			Config::axes::joystickHorizontal::pin,
			Config::axes::joystickHorizontal::invertInput,
			&rc.getSettings().axes.joystickHorizontal
		);

		_joystickVertical.setup(
			Config::axes::joystickVertical::pin,
			Config::axes::joystickVertical::invertInput,
			&rc.getSettings().axes.joystickVertical
		);

		_ring.setup(
			Config::axes::ring::pin,
			Config::axes::ring::invertInput,
			&rc.getSettings().axes.ring
		);
	}

	Axis& Axes::getLeverLeft() {
		return _leverLeft;
	}

	Axis& Axes::getLeverRight() {
		return _leverRight;
	}

	Axis& Axes::getJoystickHorizontal() {
		return _joystickHorizontal;
	}

	Axis& Axes::getJoystickVertical() {
		return _joystickVertical;
	}

	Axis& Axes::getRing() {
		return _ring;
	}

	void Axes::tick() {
		const auto time = esp_timer_get_time();

		if (time < _tickTime)
			return;

		_tickTime = time + 1'000'000 / Config::axes::tickRateHz;

		_leverLeft.tick();
		_leverRight.tick();
		_joystickHorizontal.tick();
		_joystickVertical.tick();
		_ring.tick();
	}
}
