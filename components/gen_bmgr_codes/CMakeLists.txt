# Board information output
message(STATUS "Selected Board: esp32_s3_touch_amoled_1_75")
message(STATUS "Board Path: /Users/carlos/Documents/Codex/2026-05-18/https-esp-claw-com-en-flash/chatbot/boards/waveshare/esp32_s3_touch_amoled_1_75")

idf_component_register(
    SRC_DIRS "." "../../boards/waveshare/esp32_s3_touch_amoled_1_75"
    INCLUDE_DIRS "." "../../boards/waveshare/esp32_s3_touch_amoled_1_75"
    REQUIRES esp_board_manager
)

# This is equivalent to adding WHOLE_ARCHIVE option to the idf_component_register call above:
idf_component_set_property(${COMPONENT_NAME} WHOLE_ARCHIVE TRUE)
