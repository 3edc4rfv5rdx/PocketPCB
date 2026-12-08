add_executable(pocketpcb main.cpp)
# On Windows a program with windows only, opened without a console.
set_target_properties(pocketpcb PROPERTIES WIN32_EXECUTABLE TRUE)
target_link_libraries(pocketpcb PRIVATE pocketpcb_gui)
install(TARGETS pocketpcb RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
