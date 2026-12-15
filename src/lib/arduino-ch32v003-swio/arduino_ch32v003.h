/**
 * @brief Service the PicoRVD-compatible CH32 SWIO binary protocol.
 */
void arduino_ch32v003();

/**
 * @brief Initialize the PicoRVD-compatible binary mode.
 */
void arduino_ch32v003_setup(void);

/**
 * @brief Release PicoRVD binary mode resources.
 */
void arduino_ch32v003_cleanup(void);
extern const char arduino_ch32v003_name[];