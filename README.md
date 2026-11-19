# WebMethods

![Static Badge](https://img.shields.io/badge/release-v.1.0.0-red)
[![Codacy Badge](https://app.codacy.com/project/badge/Grade/bc7a98a0666f40daa9dd751e582d7342)](https://app.codacy.com?utm_source=gh&utm_medium=referral&utm_content=&utm_campaign=Badge_grade)
![Static Badge](https://img.shields.io/badge/license-MIT-blue)

An RPC-oriented WebTransport server networking library for C++

**samples/basic_server.cpp**
```cpp
#include <web_methods.h>

#include <iostream>
#include <string>
#include <format>

// define method ids
using namespace web_methods::types;
enum class ClientMethods : MethodId {
  TellServer = 0,
  AskServerQuestion = 1,
  GetServerTimeZone = 2
};

int main() {
  web_methods::ServerSocket socket;

  // bind a lambda function synchronously over reliable transport (WebTransport bidirectional streams)
  socket.onClientEvent(TransportType::Reliable, ExecutionModel::Sync, ClientMethods::TellServer, [](const web_methods::Event& event) {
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

# Features

- WebTransport bidirectional/unidirectional streams and datagrams
- Lambda function capable client method binding
- Synchronous and asynchronous execution models