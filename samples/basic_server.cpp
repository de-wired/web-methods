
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