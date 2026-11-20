# hello - the smallest game on the engine. Links only `engine`, has its own data/.
# The data folder is copied next to the exe on every build: the engine looks for data/ next to
# the exe first, and above it there is the data/ of Pixel Realm, which is not ours.
# On Android data/ goes into the APK assets instead (platforms/android).
engine_add_game(hello main.cpp)
target_link_libraries(hello PRIVATE engine)
if(MINGW)
    target_link_options(hello PRIVATE -static)
endif()

if(NOT ANDROID)
    add_custom_target(hello_data ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                ${CMAKE_CURRENT_SOURCE_DIR}/data $<TARGET_FILE_DIR:hello>/data
        COMMENT "hello: copying data/")
    add_dependencies(hello hello_data)
endif()
