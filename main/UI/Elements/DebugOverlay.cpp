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
		_layoutDeltaTimeUs = rc.getLayoutDeltaTimeUs();
		_renderDeltaTimeUs = rc.getRenderDeltaTimeUs();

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
		int32_t y = 7;

		std::array<char, 64> text;
		
		// Big fucking FPS counter
		const auto totalDeltaTimeUs =
			_tickDeltaTimeUs
			+ _layoutDeltaTimeUs
			+ _renderDeltaTimeUs;
		
		std::snprintf(text.data(), text.size(), "%" PRIu32, totalDeltaTimeUs > 0 ? 1'000'000 / totalDeltaTimeUs : 0);
		
		renderer->putText(
			Point(x, y),
			&Theme::fontSmall,
			4,
			&Theme::yellow,
			text.data()
		);

		y += Theme::fontSmall.getLineHeight(4) + 5;

		const auto nextLine = [&y] {
			y += Theme::fontNormal.getLineHeight() + 2;
		};

		const auto renderLine = [&renderer, x, &y, &nextLine, &text](const Color* color = &Theme::magenta1) {
			renderer->putText(Point(x, y), &Theme::fontNormal, color, text.data());
			nextLine();
		};

		std::snprintf(text.data(), text.size(), "CPU: %" PRIu32 " MHz", _CPUFreq / 1'000'000);
		renderLine();
		
		std::snprintf(text.data(), text.size(), "Heap: %" PRIu32 " kB", _heapFree / 1024);
		renderLine();
		
		std::snprintf(
			text.data(),
			text.size(),
			"Battery: %" PRIu8 "%%, %" PRIu32 " mV",
			_batteryChargePercent,
			_batteryVoltageMV
		);

		renderLine();

		std::snprintf(text.data(), text.size(), "Packets: RX %" PRIu16 ", TX %" PRIu16, _RXPacketRate, _TXPacketRate);
		renderLine();
		
		nextLine();

		// Timings
		std::snprintf(text.data(), text.size(), "Tick: %" PRIu32 " ms", _tickDeltaTimeUs / 1000);
		renderLine();

		std::snprintf(text.data(), text.size(), "Layout: %" PRIu32 " ms", _layoutDeltaTimeUs / 1000);
		renderLine();

		std::snprintf(text.data(), text.size(), "Render: %" PRIu32 " ms", _renderDeltaTimeUs / 1000);
		renderLine();
	}
}
