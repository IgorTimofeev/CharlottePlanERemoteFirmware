file(GLOB_RECURSE pizda_sources "*.cpp")

idf_component_register(
    SRCS ${pizda_sources}
    INCLUDE_DIRS "."
    REQUIRES
        esp_driver_ledc
        nvs_flash
        esp_adc
		YOBA
		CPP-EMA-filter
		CPP-units-of-measurement
		CPP-bit-stream
		CPP-PID-controller
		CPP-circular-queue
		ESP-IDF-SX1262
		ESP-IDF-buzzer-audio
		ESP-IDF-ADC-voltmeter
		ESP-IDF-NVS-extensions
)

component_compile_options("-frtti")