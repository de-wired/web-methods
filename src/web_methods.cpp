
#include <ranges>
#ifdef _WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <sys/socket.h>
    #include <netdb.h>
#endif

#include <web_methods.h>

#include <cstring>
#include <iostream>

namespace web_methods {

// synchronous event constructor
Event::Event(
  const std::span<const uint8_t> stream,
  const wtf_session_t& session,
  const TransportType reliability,
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
) : stream(stream),
  reliability(reliability),
  session(session),
  streamSession(streamSession) {}

// asynchronous event constructor
Event::Event(
  std::vector<uint8_t> stream,
  const wtf_session_t& session,
  const TransportType reliability,
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
) : localStream(std::move(stream)),
  stream(*localStream),
  reliability(reliability),
  session(session),
  streamSession(streamSession) {}

void Event::sendStream(const std::span<const uint8_t> buffer) const {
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

std::string Event::getClientAddress() const {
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



ServerSocket::StreamContext::StreamContext(
  const wtf_session_t &session,
  ServerSocket& socket
) : session(session), socket(socket) {
  wtf_session_ref(const_cast<wtf_session_t*>(&session));
}

ServerSocket::StreamContext::~StreamContext() {
  wtf_session_unref(const_cast<wtf_session_t*>(&session));
}



ServerSocket::ServerSocket() {
  certConfig.cert_type = WTF_CERT_TYPE_FILE;
  contextConfig.log_level = WTF_LOG_LEVEL_NONE;

  serverConfig.draft = WTF_WEBTRANSPORT_DRAFT_AUTO;
  serverConfig.cert_config = &certConfig;

  serverConfig.connection_validator = &ServerSocket::onConnection;
  serverConfig.session_callback = &ServerSocket::sessionCallback;

  serverConfig.user_context = this;

  wtf_context_t *contextPtr{};

  const wtf_result_t result = wtf_context_create(
      &contextConfig,
      &contextPtr
  );

  if (result != WTF_SUCCESS || contextPtr == nullptr)
    throw std::runtime_error("Failed to create WebTransport context");

  context.reset(contextPtr);
}

ServerSocket::~ServerSocket() {
  {
    std::lock_guard lock(methodsMutex);
    stopping = true;
  }

  if (listening)
    close();

  for (auto &method : methodsMap | std::views::values) {
    while (method.activeCalls.load(std::memory_order_acquire) != 0)
      std::this_thread::yield();
  }

  {
    std::vector<std::jthread> workers;

    std::lock_guard lock(workerMutex);
    workers.swap(workerThreads);
  }

}

wtf_connection_decision_t ServerSocket::onConnection(
  const wtf_connection_request_t* request,
  wtf_connection_response_t* response,
  void *context
  ) {

  return WTF_CONNECTION_ACCEPT;
}

void ServerSocket::streamCallback(const wtf_stream_event_t *event) {
  auto *context = static_cast<StreamContext*>(event->user_context);

  if (!context)
    return;

  auto &socket = static_cast<ServerSocket&>(context->socket);
  const auto &session = static_cast<const wtf_session_t&>(context->session);

  std::vector<uint8_t> &buffer = context->receiveBuffer;
  std::optional<MethodId> &id = context->earlyMethodId;
  size_t &flushThreshold = context->dataFlushThreshold;

  switch (event->type) {
  case WTF_STREAM_EVENT_DATA_RECEIVED: {
    std::size_t totalLength = 0;

    for (uint32_t i = 0; i < event->data_received.buffer_count; ++i)
      totalLength += event->data_received.buffers[i].length;

    if (flushThreshold != 0 && (buffer.size() > flushThreshold ||
     totalLength > flushThreshold - buffer.size())) {
      context->allowAccumulation = false;

      buffer.clear(); // client has violated the size threshold, immediately flush the data and terminate the stream
      wtf_stream_close(event->stream);

      break;
    }

    buffer.reserve(buffer.size() + totalLength);

    for (uint32_t i = 0; i < event->data_received.buffer_count; ++i) {
      const auto& [length, data] = event->data_received.buffers[i];

      if (length > 0)
        buffer.insert(buffer.end(), data, data + length);
    }

    if (!id.has_value()) {
      if (buffer.size() < sizeof(MethodId))
        break;

      id.emplace();
      std::memcpy(&id.value(), buffer.data(), sizeof(MethodId));

      {
        std::lock_guard lock(socket.methodsMutex);

        const auto methodDataEntry = socket.methodsDataMap.find(id.value());

        if (methodDataEntry == socket.methodsDataMap.end()) {
          // technically the client didn't do anything wrong,
          // however at this stage the memory or logic is probably busted so it's best to terminate the stream
          // since we cannot throw exceptions in a c callback boundary
          context->allowAccumulation = false;

          buffer.clear();
          wtf_stream_close(event->stream);
          break;
        }

        flushThreshold = methodDataEntry->second.streamMaxThreshold;
      }

      if (flushThreshold != 0 && buffer.size() > flushThreshold) {
        context->allowAccumulation = false;
        buffer.clear();
        wtf_stream_close(event->stream);
        break;
      }
    }

    break;
  }

  case WTF_STREAM_EVENT_PEER_CLOSED: {
    if (!context->allowAccumulation)
      break;

    const auto transportType = wtf_stream_get_type(event->stream) == WTF_STREAM_BIDIRECTIONAL
      ? TransportType::Reliable
      : TransportType::ReliableNoReply;

    const std::span<const uint8_t> stream{buffer};
    socket.callMethod(stream, session, transportType, std::cref(*event->stream));

    buffer.clear();

    break;
  }

  case WTF_STREAM_EVENT_CLOSED: {
    std::unique_ptr<StreamContext> contextOwner{context};
    break;
  }

  default:
    break;
  }
}

void ServerSocket::sessionCallback(const wtf_session_event_t *session) {
  auto &sessionHandle = session->session;
  const auto &socket = static_cast<ServerSocket*>(
      wtf_session_get_context(sessionHandle)
  );

  if (!socket)
    // c callback boundary, throwing an exception is undefined
    return;

  switch (session->type) {
  case WTF_SESSION_EVENT_CONNECTED:
    ++socket->sessionConnections;

    break;

  case WTF_SESSION_EVENT_DISCONNECTED:
    if (socket->sessionConnections > 0)
      --socket->sessionConnections;

    break;

  case WTF_SESSION_EVENT_STREAM_OPENED: {
    auto *stream = session->stream_opened.stream;

    auto *context = new StreamContext{
      *session->session,
      *socket
    };

    wtf_stream_set_context(stream, context);
    wtf_stream_set_callback(stream, streamCallback);

    break;
  }

  case WTF_SESSION_EVENT_DATAGRAM_RECEIVED: {
    const auto &[length, packet] = session->datagram_received;

    const std::span stream{packet, length};
    socket->callMethod(stream, *session->session, TransportType::Unreliable);

    break;
  }

  default:
    break;
  }
};

void ServerSocket::callMethod(
  const std::span<const uint8_t> stream,
  const wtf_session_t &session,
  const TransportType reliability,
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession)
{
  if (stream.size() < sizeof(MethodId))
    return; // client fault, silently ignore

  MethodId id;
  std::memcpy(&id, stream.data(), sizeof(MethodId));

  const auto handledStream = stream.subspan(sizeof(id));

  MethodHandle *method{nullptr};

  {
    std::lock_guard lock(methodsMutex);

    if (stopping)
      return;

    const auto methodElement = methodsMap.find(id);

    if (methodElement == methodsMap.end()) {
      return; // client fault, silently ignore
    }

    if (methodElement->second.reliability != reliability) {
      return; // client fault, silently ignore
    }

    method = &methodElement->second;
    method->activeCalls.fetch_add(1, std::memory_order_relaxed);
  }


  const bool isStreamSession = static_cast<bool>(streamSession);
  const auto streamHandle = streamSession
    ? const_cast<wtf_stream_t*>(&streamSession->get())
    : nullptr;

  if (method->threading == ExecutionModel::Async) {
    {
      const auto sessionHandle = const_cast<wtf_session_t *>(&session);
      std::lock_guard lock(workerMutex);

      wtf_session_ref(sessionHandle);

      if (isStreamSession)
        wtf_stream_ref(streamHandle);

      workerThreads.emplace_back([
        method,
        sessionHandle,
        isStreamSession,
        streamHandle,
        handledStream = std::vector(
          handledStream.begin(),
          handledStream.end()
        ),
        reliability,
        streamSession
      ] mutable {
        const Event clientEvent{
          std::move(handledStream),
          *sessionHandle,
          reliability,
          streamSession
        };

        try {
          method->call(clientEvent);
        } catch (...) {}

        method->activeCalls.fetch_sub(1, std::memory_order_release);

        // dereference in unwinding order to avoid ub
        if (isStreamSession) {
          wtf_stream_close(streamHandle);
          wtf_stream_unref(streamHandle);
        }

        wtf_session_unref(sessionHandle);
      });
    }
  } else {
    const Event clientEvent{
      handledStream,
      session,
      reliability,
      streamSession
    };

    try {
      method->call(clientEvent);
    } catch (...) {}

    if (isStreamSession)
      wtf_stream_close(streamHandle);

    method->activeCalls.fetch_sub(1, std::memory_order_release);
  }
}

void ServerSocket::addClientMethod(
  const TransportType reliability,
  const ExecutionModel threading,
  const MethodId id,
  const EventMethod &method)
{
  std::lock_guard lock(methodsMutex);

  methodsDataMap.try_emplace(id);

  if (auto [it, inserted] =
    methodsMap.try_emplace(id, method, reliability, threading);
    !inserted)
    throw std::logic_error("Client method already registered");
}

void ServerSocket::removeMethod(const MethodId id, MethodRemovalScope removalScope) {
  {
    std::lock_guard lock(methodsMutex);

    const auto method = methodsMap.find(id);

    if (method == methodsMap.end())
      throw std::logic_error("Client method does not exist");

    while (method->second.activeCalls.load(std::memory_order_acquire) != 0)
      std::this_thread::yield();

    methodsMap.erase(method);
  }

  if (removalScope == MethodRemovalScope::RemoveWithData)
    removeMethodData(id);
}

void ServerSocket::removeMethodData(const MethodId id) {
  std::lock_guard lock(methodsMutex);

  const auto methodData = methodsDataMap.find(id);

  if (methodData == methodsDataMap.end())
    throw std::logic_error("Client method data does not exist");

  if (methodsMap.contains(id)) {
    methodData->second = MethodData{};
  } else {
    methodsDataMap.erase(methodData);
  }
}

void ServerSocket::setMethodStreamLimit(const MethodId id, const size_t threshold) {
  std::lock_guard lock(methodsMutex);

  auto [methodData, inserted] = methodsDataMap.try_emplace(id);
  methodData->second.streamMaxThreshold = threshold;
}

void ServerSocket::applyCertificate(const FilePath &cert, const FilePath &key) {
  certPath = cert.string();
  certConfig.cert_data.file.cert_path = certPath.c_str();

  keyPath = key.string();
  certConfig.cert_data.file.key_path = keyPath.c_str();
}

void ServerSocket::close() {
  if (!listening)
    throw std::logic_error("Cannot close socket when it is already closed");

  if (wtf_server_stop(server.get()) != WTF_SUCCESS)
    throw std::runtime_error("Failed to stop server");

  listening = false;
}

void ServerSocket::listen(const uint16_t port, const std::string &host) {
  if (listening)
    throw std::logic_error("Cannot start listening when socket is currently listening");

  serverHost = host;

  serverConfig.host = serverHost.c_str();
  serverConfig.port = port;

  wtf_server_t *serverPtr{};

  const wtf_result_t result =
    wtf_server_create(
      context.get(),
      &serverConfig,
      &serverPtr
    );

  if (result != WTF_SUCCESS || serverPtr == nullptr)
    throw std::runtime_error("Failed to construct WebTransport server");

  server.reset(serverPtr);

  if (wtf_server_start(server.get()) != WTF_SUCCESS)
    throw std::runtime_error("Failed to start WebTransport server");

  listening = true;
}

bool ServerSocket::isListening() const {
  return listening;
}

int ServerSocket::getSessionConnections() const {
  return sessionConnections;
}

} // namespace web_methods
