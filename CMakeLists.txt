# L6: built-in app. Talks to the OS only through the gate.
if(ESP_PLATFORM)
  idf_component_register(SRCS "app_meshtastic.c" "meshtastic_texts.c"
                         INCLUDE_DIRS "include"
                         REQUIRES mc_gate)
else()
  add_library(app_meshtastic STATIC app_meshtastic.c meshtastic_texts.c)
  target_include_directories(app_meshtastic PUBLIC include)
  target_link_libraries(app_meshtastic PUBLIC mc_gate)
endif()
