#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>
#include <nvs.h>
#include <esp_adc/adc_continuous.h>

#include "RC.hpp"
#include "Config.hpp"
#include "Resources/Sounds.hpp"
#include "Resources/Images.hpp"
#include "UI/Navigation/Routes.hpp"

namespace pizda {
	using namespace YOBA;

	RC& RC::getInstance() {
		static auto instance = RC();

		return instance;
	}

	[[noreturn]] void RC::start() {
		// First, let's render a splash screen while we wait for the peripherals to finish warming up

		// SPI
		{
			spi_bus_config_t config {};
			config.mosi_io_num = config::SPI::MOSI;
			config.miso_io_num = config::SPI::MISO;
			config.sclk_io_num = config::SPI::SCK;
			config.quadwp_io_num = -1;
			config.quadhd_io_num = -1;

			// Common transfer size for display & XCVR
			config.max_transfer_sz = 240 * 320 * 2;

			ESP_ERROR_CHECK(spi_bus_initialize(config::SPI::hostDevice, &config, SPI_DMA_CH_AUTO));
		}

		// GPIO
		{
			// In theory, slave selects already should be pulled up on start. But who knows what can happen
			// during sequential SPI devices initialization... Let's set them to high manually just in case
			gpio_config_t g = {};
			g.pin_bit_mask = (1ULL << config::display::SS) | (1ULL << config::XCVR::SS);
			g.mode = GPIO_MODE_OUTPUT;
			g.pull_up_en = GPIO_PULLUP_DISABLE;
			g.pull_down_en = GPIO_PULLDOWN_DISABLE;
			g.intr_type = GPIO_INTR_DISABLE;
			gpio_config(&g);

			gpio_set_level(config::display::SS, true);
			gpio_set_level(config::XCVR::SS, true);
		}

		// After applying power or a hard reset, the LCD panel will be turned off, its internal pixel
		// buffer will contain random garbage, and the driver will wait for pixel data to be received
		//
		// If you turn on the LCD before sending pixels, this garbage will be immediately shown,
		// which will definitely cause bleed from videophiles eyes
		//
		// So...
		_displayInterface.setup(
			config::SPI::MOSI,
			config::SPI::SCK,
			config::display::SS,
			config::display::DC,
			config::display::RST,
			
			config::SPI::hostDevice,
			config::display::SPIMode,
			config::display::SPIFrequencyHz
		);

		_display.setup(
			&_displayInterface,

			Size(240, 320),
			Rotation::none,
			ColorModel::RGB565
		);

		_renderer.setup(
			false
		);

		_renderer.setTarget(&_display);

		// Rendering splash screen
		_renderer.putImage(Rectangle(_display.getSize()), &Images::splashScreen);
		_renderer.flush();

		// Turning display on
		_display.turnOn();

		// Continuing with hardware initialization...

		// NVS is required by settings & Wi-Fi (we don't use Wi-Fi & OTA for now, but maybe we will... someday)
		{
			const auto status = nvs_flash_init();

			if (status == ESP_ERR_NVS_NO_FREE_PAGES || status == ESP_ERR_NVS_NEW_VERSION_FOUND) {
				// NVS partition was truncated and needs to be erased
				ESP_ERROR_CHECK(nvs_flash_erase());
				// Retrying init
				ESP_ERROR_CHECK(nvs_flash_init());
			}
			else {
				ESP_ERROR_CHECK(status);
			}
		}

		// ADC
		{
			adc_oneshot_unit_init_cfg_t unitConfig {};
			unitConfig.unit_id = ADC_UNIT_1;
			unitConfig.clk_src = ADC_RTC_CLK_SRC_DEFAULT;
			unitConfig.ulp_mode = ADC_ULP_MODE_DISABLE;
			ESP_ERROR_CHECK(adc_oneshot_new_unit(&unitConfig, &_ADCOneshotUnit1));
		}

		// Settings come first because they contain XCVR modulation params, ADC axes calibration data, etc.
		_settings.readAll();

		// Transceiver
		if (!_transceiver.setup())
			startErrorLoop("failed to setup XCVR");

		// Touch panel
		_touchPanel.setup(
			config::I2C::SDA,
			config::I2C::SCL,
			config::display::touch::RST,
			config::display::touch::INT,

			FT6336UTouchPanel::defaultI2CAddress,
			config::display::touch::I2CFrequencyHz
		);

		_application.addHID(&_touchPanel);

		// Encoder
		_encoder.setup();
		_encoder.setMinimumDelta(4);
		_application.addHID(&_encoder);

		// Analog axes
		_axes.setup();

		// Battery
		{
			adc_unit_t ADCUnit;
			adc_channel_t ADCChannel;
			ESP_ERROR_CHECK(adc_continuous_io_to_channel(config::battery::remote::pin, &ADCUnit, &ADCChannel));

			_batteryVoltmeter.setup(
				ADCUnit,
				getAssignedADCOneshotUnit(ADCUnit),
				ADCChannel,

				config::battery::remote::dividerResistanceR1,
				config::battery::remote::dividerResistanceR2
			);

			_battery.setup(
				&_batteryVoltmeter,
				config::battery::remote::voltageMin,
				config::battery::remote::voltageMax,
				8
			);
		}

		// Audio player
		_audioPlayer.setup();

		// Initializing OOP-based UI instead of direct rendering & showing main page
		Theme::setup();

		_application.setRenderer(&_renderer);
		_application.setBackgroundColor(&Theme::bg1);
		_application += &_pageLayout;
		_application += &_openMenuButton;

		setRoute(&Routes::MFD);
		updateDebugOverlayVisibility();

		// WHOOP WHOOP TERRAIN AHEAD
		_audioPlayer.play(&Sounds::boot);

		// This shit is blazingly 🔥 fast 🚀, so letting user enjoy logo for a few moments
		vTaskDelay(pdMS_TO_TICKS(500));

		int64_t timeUs;

		while (true) {
			timeUs = esp_timer_get_time();

			// Processing analog axes & battery in main task, because this is the only guaranteed way
			// to get rid of electromagnetic interference from SPI/XCVR. Sounds ridiculous, but...)))
			_axes.tick();
			batteryTick();

			// Interpolating various data - mostly received from aircraft
			interpolateData();

			// Processing events & rendering UI
			_application.tick();

			_tickDeltaTimeUs = esp_timer_get_time() - timeUs;

			timeUs = esp_timer_get_time();
			_application.updateLayout();
			_layoutDeltaTimeUs = esp_timer_get_time() - timeUs;

			timeUs = esp_timer_get_time();
			_application.render();
			_renderDeltaTimeUs = esp_timer_get_time() - timeUs;

			// 60 FPS is hardly achievable on SPI screens, so let's treat it as an unattainable ideal
			vTaskDelay(1);
		}
	}

	float RC::applyEMA(const float oldValue, const float newValue, const float factor) const {
		return
			_settings.personalization.dataInterpolation
			? EMAFilter::apply(oldValue, newValue, factor)
			: newValue;
	}
	
	float RC::applyEMAToAngle(const float oldValue, const float newValue, const float factor) const {
		return
			_settings.personalization.dataInterpolation
			? EMAFilter::applyToAngle(oldValue, newValue, factor)
			: newValue;
	}
	
	void RC::interpolateData() {
		const auto deltaTimeUs = esp_timer_get_time() - _dataInterpolationTime;
		_dataInterpolationTime = esp_timer_get_time();

		// Principle of calculating the interpolation factor:
		//
		// factorPerSecond -> 1'000'000 us
		// factorPerTick -> deltaTime us
		//
		// factorPerTick = factorPerSecond * deltaTime / 1'000'000

		// Fast
		float EMAFFactor = EMAFilter::getDeltaTimeUsFactor(5.0f, deltaTimeUs);
		
		// Pitch
		_aircraftData.computed.pitchRad = applyEMAToAngle(
			_aircraftData.computed.pitchRad,
			_aircraftData.raw.pitchRad,
			EMAFFactor
		);
		
		// Roll
		_aircraftData.computed.rollRad = applyEMAToAngle(
			_aircraftData.computed.rollRad,
			_aircraftData.raw.rollRad,
			EMAFFactor
		);
		
		// Yaw
		_aircraftData.computed.yawRad = applyEMAToAngle(
			_aircraftData.computed.yawRad,
			_aircraftData.raw.yawRad,
			EMAFFactor
		);
		
		// Heading
		_aircraftData.computed.headingDeg = Math::normalizeAngleDeg360(Math::toDegrees(-_aircraftData.computed.yawRad));
//		ESP_LOGI("PIZDA", "raw: %f, raw deg: %f, computed: %f, deg: %f, heading: %f", _aircraftData.raw.yawRad, Math::toDegrees(-_aircraftData.raw.yawRad), _aircraftData.computed.yawRad, Math::toDegrees(_aircraftData.computed.yawRad), _aircraftData.computed.headingDeg);

		// Coordinates
		_aircraftData.computed.coordinates.setLatitude(applyEMA(
			_aircraftData.computed.coordinates.getLatitude(),
			_aircraftData.raw.coordinates.getLatitude(),
			EMAFFactor
		));

		_aircraftData.computed.coordinates.setLongitude(applyEMA(
			_aircraftData.computed.coordinates.getLongitude(),
			_aircraftData.raw.coordinates.getLongitude(),
			EMAFFactor
		));

		_aircraftData.computed.coordinates.setAltitude(applyEMA(
			_aircraftData.computed.coordinates.getAltitude(),
			_aircraftData.raw.coordinates.getAltitude(),
			EMAFFactor
		));

		// Slip & skid
		_aircraftData.computed.slipAndSkidFactor = applyEMA(
			_aircraftData.computed.slipAndSkidFactor,
			_aircraftData.raw.slipAndSkidFactor,
			EMAFFactor
		);

		// Flight path vector
		_aircraftData.computed.flightPathVectorPitchRad = applyEMA(
			_aircraftData.computed.flightPathVectorPitchRad,
			_aircraftData.raw.flightPathVectorPitchRad,
			EMAFFactor
		);
		
		_aircraftData.computed.flightPathVectorYawRad = applyEMA(
			_aircraftData.computed.flightPathVectorYawRad,
			_aircraftData.raw.flightPathVectorYawRad,
			EMAFFactor
		);
		
		// Flight director
		_aircraftData.computed.autopilot.rollRad = applyEMA(
			_aircraftData.computed.autopilot.rollRad,
			_aircraftData.raw.autopilot.rollRad,
			EMAFFactor
		);
		
		_aircraftData.computed.autopilot.pitchRad = applyEMA(
			_aircraftData.computed.autopilot.pitchRad,
			_aircraftData.raw.autopilot.pitchRad,
			EMAFFactor
		);

		// Throttle
		_aircraftData.computed.throttle_0_1 = applyEMA(
			_aircraftData.computed.throttle_0_1,
			static_cast<float>(_aircraftData.raw.throttle_0_255) / 255.f,
			EMAFFactor
		);

		// Normal
		EMAFFactor = EMAFilter::getDeltaTimeUsFactor(3.0f, deltaTimeUs);
		
		// Air speed
		_aircraftData.computed.airspeedKt = applyEMA(
			_aircraftData.computed.airspeedKt,
			Units::convertSpeed(_aircraftData.raw.airspeedMPS, SpeedUnit::meterPerSecond, SpeedUnit::knot),
			EMAFFactor
		);
		
		// Altitude
		_aircraftData.computed.altitudeFt = applyEMA(
			_aircraftData.computed.altitudeFt,
			Units::convertDistance(_aircraftData.raw.coordinates.getAltitude(), DistanceUnit::meter, DistanceUnit::foot),
			EMAFFactor
		);
		
		// Wind direction
		_aircraftData.computed.windDirectionRad = applyEMA(
			_aircraftData.computed.windDirectionRad,
			_aircraftData.raw.windDirectionRad,
			EMAFFactor
		);

		// Yaw trend
		_aircraftData.computed.yawTrendDeg = applyEMA(
			_aircraftData.computed.yawTrendDeg,
			_aircraftData.raw.yawTrendDeg,
			EMAFFactor
		);

		// Slower
		EMAFFactor = EMAFilter::getDeltaTimeUsFactor(1.0f, deltaTimeUs);

		// Airspeed trend
		_aircraftData.computed.airspeedTrendKt = applyEMA(
			_aircraftData.computed.airspeedTrendKt,
			Units::convertSpeed(_aircraftData.raw.airspeedTrendMPS, SpeedUnit::meterPerSecond, SpeedUnit::knot),
			EMAFFactor
		);
		
		// Altitude trend
		_aircraftData.computed.altitudeTrendFt = applyEMA(
			_aircraftData.computed.altitudeTrendFt,
			Units::convertDistance(_aircraftData.raw.altitudeTrendM, DistanceUnit::meter, DistanceUnit::foot),
			EMAFFactor
		);
		
		// Vertical speed
		_aircraftData.computed.verticalSpeedFPM = applyEMA(
			_aircraftData.computed.verticalSpeedFPM,
			Units::convertDistance(_aircraftData.raw.verticalSpeedMPM, DistanceUnit::meter, DistanceUnit::foot),
			EMAFFactor
		);
		
		// Smooth as fuck
		EMAFFactor = EMAFilter::getDeltaTimeUsFactor(0.5f, deltaTimeUs);
	}

	void RC::batteryTick() {
		if (esp_timer_get_time() < _batteryTickTime)
			return;

		_battery.tick();

		_batteryTickTime = esp_timer_get_time() + 1'000'000 / (1 * 8);
	}

	// ------------------------- Data -------------------------

	Application& RC::getApplication() {
		return _application;
	}
	
	RemoteData& RC::getRemoteData() {
		return _remoteData;
	}
	
	AircraftData& RC::getAircraftData() {
		return _aircraftData;
	}

	NavigationData& RC::getNavigationData() {
		return _navigationData;
	}

	void RC::playFeedback(const Sound* sound) {
		if (_settings.personalization.audioFeedback) {
			_audioPlayer.play(sound);
		}
	}

	void RC::playFeedback() {
		playFeedback(&Sounds::feedback);
	}

	uint32_t RC::getTickDeltaTimeUs() const {
		return _tickDeltaTimeUs;
	}

	uint32_t RC::getLayoutDeltaTimeUs() const {
		return _layoutDeltaTimeUs;
	}

	uint32_t RC::getRenderDeltaTimeUs() const {
		return _renderDeltaTimeUs;
	}

	Settings& RC::getSettings() {
		return _settings;
	}
	
	AudioPlayer& RC::getAudioPlayer() {
		return _audioPlayer;
	}

	PushButtonEncoder& RC::getEncoder() {
		return _encoder;
	}

	Axes& RC::getAxes() {
		return _axes;
	}

	ADCBattery RC::getBattery() const {
		return _battery;
	}

	void RC::updateDebugOverlayVisibility() {
		if (_settings.personalization.debugOverlay) {
			if (_debugOverlay != nullptr)
				return;

			_debugOverlay = new DebugOverlay();
			_application += _debugOverlay;
		}
		else {
			if (_debugOverlay == nullptr)
				return;

			_application -= _debugOverlay;
			delete _debugOverlay;
			_debugOverlay = nullptr;
		}
	}

	const Route* RC::getRoute() const {
		return _route;
	}

	void RC::setRoute(const Route* route) {
		if (route == _route)
			return;

		_route = route;

		// Removing old page
		if (_pageLayout.getChildrenCount() > 0) {
			const auto oldPage = _pageLayout[0];

			_pageLayout.removeChildAt(0);

			delete oldPage;
		}

		// Adding new page
		if (_route)
			_pageLayout += _route->buildElement();
	}
	
	RemoteTransceiver& RC::getTransceiver() {
		return _transceiver;
	}

	[[noreturn]] void RC::startErrorLoop(const char* error) {
		ESP_LOGE(_logTag, "%s", error);
		
		while (true) {
			vTaskDelay(pdMS_TO_TICKS(1'000));
		}
	}
}