
#include <web_methods.h>

#include <iostream>
#include <string>

// define method caller ids
using namespace web_methods::types;
enum ClientMethods : MethodId {
  TellServer = 0,
  AskServerQuestion = 1,
  GetServerTimeZone = 2
};

int main() {
  web_methods::ServerSocket socket;

  // bind a lambda function synchronously over unreliable transport (Webtransport Datagrams)
  socket.onClientEvent(TransportType::Unreliable, ExecutionModel::Sync, ClientMethods::TellServer, [](const web_methods::Event& event) {
    const std::string message{event.stream.begin(), event.stream.end()};
    std::cout << "Client said: " << message << '\n';

    return std::string{"Hello Client!"};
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