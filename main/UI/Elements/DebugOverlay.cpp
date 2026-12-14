#include <cstdio>
#include <inttypes.h>
#include <esp_private/esp_clk.h>
#include <esp_timer.h>

#include "UI/Elements/DebugOverlay.hpp"
#include "RC.hpp"

namespace pizda {
	DebugOverlay::DebugOverlay() {
		setVisibleForPointerEvents(false);
	}

	void DebugOverlay::onTick() {
		Element::onTick();

		invalidateRender();

		const auto timeUs = esp_timer_get_time();

		if (timeUs < _valueUpdateTimeUs)
			return;

		auto& rc = RC::getInstance();

		_tickDeltaTimeUs = rc.getTickDeltaTimeUs();
		_CPUFreq = static_cast<uint32_t>(esp_clk_cpu_freq());
		_heapFree = esp_get_free_heap_size();

		_RXPacketRate = rc.getTransceiver().getRXPacketRate();
		_TXPacketRate = rc.getTransceiver().getTXPacketRate();

		_batteryChargePercent = static_cast<uint8_t>(rc.getBattery().getChargeUint16() * 100 / 0xFFFF);
		_batteryVoltageMV = rc.getBattery().getVoltmeter()->getSourceVoltageMV();

		_valueUpdateTimeUs = timeUs + _valueUpdateIntervalUs;
	}

	void DebugOverlay::onRender(Renderer* renderer, const Rectangle& bounds) {
		int32_t x = 10;
		int32_t y = 5;

		// Big fucking FPS counter
		renderer->putText(
			Point(x, y),
			&Theme::fontSmall,
			4,
			&Theme::yellow,
			std::to_string(_tickDeltaTimeUs > 0 ? 1'000'000 / _tickDeltaTimeUs : 0)
		);

		y += Theme::fontSmall.getLineHeight(4);

		const auto renderLine = [&renderer, x, &y](const std::string_view text, const Color* color = &Theme::magenta1, const uint8_t scale = 1) {
			renderer->putText(Point(x, y), &Theme::fontNormal, scale, color, text);

			y += Theme::fontNormal.getLineHeight(scale) + 2;
		};

		char buffer[64];

		std::snprintf(buffer, sizeof(buffer), "CPU freq: %" PRIu32 " MHz", _CPUFreq / 1'000'000);
		renderLine(buffer);

		std::snprintf(buffer, sizeof(buffer), "Heap free: %" PRIu32 " kB", _heapFree / 1024);
		renderLine(buffer);

		std::snprintf(buffer, sizeof(buffer), "Tick: %" PRIu32 " ms", _tickDeltaTimeUs / 1000);
		renderLine(buffer);

		std::snprintf(buffer, sizeof(buffer), "Packet rate: RX %" PRIu16 ", TX %" PRIu16, _RXPacketRate, _TXPacketRate);
		renderLine(buffer);

		std::snprintf(
			buffer,
			sizeof(buffer),
			"Battery: %" PRIu8 "%%, %" PRIu32 " mV",
			_batteryChargePercent,
			_batteryVoltageMV
		);

		renderLine(buffer);
	}
}
