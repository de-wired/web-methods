
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <sys/socket.h>
    #include <netdb.h>
#endif

#include <server_socket.h>

namespace web_methods {

ClientEvent::ClientEvent(
  const std::span<const uint8_t> stream,
  const wtf_session_t& session,
  const TransportType reliability,
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
) : stream(stream),
  reliability(reliability),
  session(session),
  streamSession(streamSession) {}

ClientEvent::ClientEvent(
  std::vector<uint8_t> stream,
  const wtf_session_t& session,
  const TransportType reliability,
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
) : localStream(std::move(stream)),
  stream(*localStream),
  reliability(reliability),
  session(session),
  streamSession(streamSession) {}

void ClientEvent::sendStream(const std::span<const uint8_t> buffer) const {
  switch (reliability) {
  case TransportType::Unreliable:
    wtf_session_send_datagram_copy(
      const_cast<wtf_session_t*>(&session),
      buffer.data(),
      buffer.size()
    );

    break;

  case TransportType::Reliable: {
    wtf_stream_send_copy(
      const_cast<wtf_stream_t*>(&streamSession->get()),
      buffer.data(),
      buffer.size(),
      false
    );

    break;
  }

  case TransportType::ReliableNoReply:
    throw std::logic_error("Cannot send or return data to client on a unidirectional stream");

  default:
    break;

  }
}

std::string ClientEvent::getClientAddress() const {
  sockaddr_storage address{};
  size_t addressSize = sizeof(address);

  const wtf_result_t result = wtf_session_get_peer_address(
      const_cast<wtf_session_t*>(&session),
      &address,
      &addressSize
  );

  if (result != WTF_SUCCESS)
    return {};

  char host[NI_MAXHOST]{};

  const int status = getnameinfo(
    reinterpret_cast<const sockaddr*>(&address),
    static_cast<socklen_t>(addressSize),
    host,
    sizeof(host),
    nullptr,
    0,
    NI_NUMERICHOST
  );

  if (status != 0)
    return {};

  return std::string{host};
}

}