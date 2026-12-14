#pragma once

#include <YOBA/Core.hpp>
#include <YOBA/UI.hpp>

namespace pizda {
	using namespace YOBA;

	class DebugOverlay : public Control {
		public:
			DebugOverlay();

		protected:
			void onTick() override;
			void onRender(Renderer* renderer, const Rectangle& bounds) override;

		private:
			constexpr static int32_t _valueUpdateIntervalUs = 500'000;
			int32_t _valueUpdateTimeUs = 0;

			uint32_t _tickDeltaTimeUs = 0;
			uint32_t _layoutDeltaTimeUs = 0;
			uint32_t _renderDeltaTimeUs = 0;

			uint32_t _CPUFreq = 0;
			uint32_t _heapFree = 0;

			uint16_t _RXPacketRate = 0;
			uint16_t _TXPacketRate = 0;

			uint8_t _batteryChargePercent = 0;
			uint32_t _batteryVoltageMV = 0;

	};
}