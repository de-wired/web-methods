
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