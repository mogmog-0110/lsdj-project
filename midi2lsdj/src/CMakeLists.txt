add_executable(midi2lsdj
    main.cpp
    args.cpp
    voice.cpp
    packer.cpp
    instruments.cpp
)
target_link_libraries(midi2lsdj PRIVATE liblsdj midifile)
target_include_directories(midi2lsdj PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(dump_sav
    dump_sav_main.cpp
)
target_link_libraries(dump_sav PRIVATE liblsdj)
target_include_directories(dump_sav PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
