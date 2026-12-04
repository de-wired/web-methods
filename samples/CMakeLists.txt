
add_executable(basic_server basic_server.cpp)
target_link_libraries(basic_server PRIVATE web_methods)

install(
        TARGETS basic_server
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)