# WebMethods

![Static Badge](https://img.shields.io/badge/release-v.1.0.0-red)
[![Codacy Badge](https://app.codacy.com/project/badge/Grade/bc7a98a0666f40daa9dd751e582d7342)](https://app.codacy.com?utm_source=gh&utm_medium=referral&utm_content=&utm_campaign=Badge_grade)
![Static Badge](https://img.shields.io/badge/license-MIT-blue)

An RPC-oriented WebTransport server networking library for C++

**samples/basic_server.cpp**
```cpp
#include <server_socket.h>

#include <format>
#include <iostream>
#include <string>

using namespace web_methods::types;
using namespace web_methods::data_sizes;

enum class ClientMethods : MethodId {
  SendMessage = 0,
  AskServerQuestion = 1,
  GetServerTimeZone = 2
};

int main() {
  web_methods::ServerSocket socket;

  // set a flush threshold of 128 bytes to prevent memory overflow from oversized client streams
  socket.setMethodStreamLimit(ClientMethods::SendMessage, 128);
  //socket.setMethodStreamLimit(ClientMethods::SendMessage, 4 * MiB);

  // bind a lambda function synchronously over reliable transport (WebTransport bidirectional streams)
  socket.onClientEvent(TransportType::Reliable, ExecutionModel::Sync, ClientMethods::SendMessage, [](const web_methods::ClientEvent &event) {
    const std::string message{event.stream.begin(), event.stream.end()};
    const std::string client{event.getClientAddress()};

    std::cout << client << " said: " << message << '\n';

    return std::format("Hello {}!", client);
  });

  const std::filesystem::path key{"server.key"};
  const std::filesystem::path cert{"server.crt"};

  socket.applyCertificate(cert, key);
  socket.listen(8080, "0.0.0.0");

  std::cout << "Server socket listening on port 8080 on host 0.0.0.0\n";

  std::cin.get(); // yield until further console input

  std::cout << "Closing server socket\n";

  socket.close();

  return 0;
}
```

*WebMethods is currently very new and may lack documentation in areas,
if there are any lacking QoL features and bugs please report it in issues.*

# Features

- WebTransport bidirectional/unidirectional streams and datagrams
- Lambda-based client method binding
- Synchronous and asynchronous execution models
- Progressively disclosed API library model
- Doxygen documentation

# Building

**[Linux]**

1. Install OpenSSL
    - Use a suitable package manager available in your distro to install OpenSSL
    ```bash
    sudo apt update
    sudo apt install libssl-dev
    ```
    ```bash
    sudo pacman -Syu
    sudo pacman -S base-devel openssl
    ```
2. Git clone the library into your project
    ```bash
    git clone --recurse-submodules https://github.com/de-wired/web-methods.git
    ```
3. Configure CMakeLists.txt
    ```cmake
    add_subdirectory(web-methods)
    ```
    ```cmake
    target_link_libraries(my-project PRIVATE web-methods)
    ```