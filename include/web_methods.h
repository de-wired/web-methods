
#pragma once

#include <wtf.h>

#include <cstdint>
#include <string>
#include <filesystem>
#include <thread>
#include <functional>

namespace web_methods {

namespace types {

enum class TransportType {
  Unreliable,
  Reliable,
  ReliableNoReply
};

enum class ExecutionModel {
  Sync,
  Async
};

using MethodId = uint32_t;

}
using namespace types;



template<typename T>
inline constexpr bool is_char_pointer_v =
  std::is_pointer_v<std::remove_cvref_t<T>> &&
  std::is_same_v<
    std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>,
    char
  >;

using WebTransportServer = std::unique_ptr<
  wtf_server_t,
  decltype(&wtf_server_destroy)
>;

using WebTransportContext = std::unique_ptr<
  wtf_context_t,
  decltype(&wtf_context_destroy)
>;

using FilePath = std::filesystem::path;



class Event {
private:
  const std::optional<std::vector<uint8_t>> localStream;

public:
  Event(
    std::span<const uint8_t> stream,
    const wtf_session_t &session,
    TransportType reliability,
    std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
  ); // synchronous event constructor

  Event(
    std::vector<uint8_t> stream,
    const wtf_session_t &session,
    TransportType reliability,
    std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
  ); // asynchronous event constructor

  const std::span<const uint8_t> stream;
  const TransportType reliability;

  void send(const bool value) const {
    send(static_cast<uint8_t>(value));
  }

  void send(const char *value) const {
    if (!value)
      return; // client fault, silently ignore

    sendStream(std::span(
      reinterpret_cast<const uint8_t*>(value),
      std::char_traits<char>::length(value)
    ));
  }

  template<typename T>
    requires (
      std::is_trivially_copyable_v<T> &&
      !std::ranges::range<const T> &&
      !is_char_pointer_v<T>
    )
  void send(const T& value) const {
    sendStream(std::span(
      reinterpret_cast<const uint8_t*>(std::addressof(value)),
      sizeof(T)
    ));
  }

  template<typename R>
    requires (
      std::ranges::contiguous_range<const R> &&
      std::ranges::sized_range<const R> &&
      std::is_trivially_copyable_v<
        std::ranges::range_value_t<const R>
      >
    )
  void send(const R& buffer) const {
    using T = std::ranges::range_value_t<const R>;

    sendStream(std::span<const uint8_t>(
      reinterpret_cast<const uint8_t*>(std::ranges::data(buffer)),
      std::ranges::size(buffer) * sizeof(T)
    ));
  }

  void send(const std::span<const uint8_t> buffer) const {
    sendStream(buffer);
  };

  [[nodiscard]] std::string getClientAddress() const;

private:
  const wtf_session_t &session;
  const std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession;

  void sendStream(std::span<const uint8_t> buffer) const;

};
using EventMethod = std::function<void(Event)>;

class ServerSocket {
public:
  ServerSocket();

  //bool onClientSession();

  template <typename ClientMethodEnum, typename ClientMethod>
    requires (
      std::is_enum_v<ClientMethodEnum> &&
      std::is_same_v<std::underlying_type_t<ClientMethodEnum>, MethodId>
    )
  void onClientEvent(
    const TransportType reliability,
    const ExecutionModel threading,
    const ClientMethodEnum id,
    ClientMethod&& method
  ) {
    onClientEvent(
      reliability,
      threading,
      static_cast<MethodId>(id),
      std::forward<ClientMethod>(method)
    );
  }

  template<typename ClientMethod>
    requires std::invocable<ClientMethod, Event>
  void onClientEvent(const TransportType reliability, const ExecutionModel threading, const MethodId id, ClientMethod&& method) {
    using ReturnType = std::invoke_result_t<ClientMethod, Event>;

    addClientMethod(
      reliability,
      threading,
      id,
      [method = std::forward<ClientMethod>(method)](Event event) mutable {
        if constexpr (std::is_void_v<ReturnType>) {
          std::invoke(method, event);
        } else {
          event.send(std::invoke(method, event));
        }
      }
    );
  };

  void removeClientMethod(TransportType reliability, MethodId id);

  void applyCertificate(const FilePath &cert, const FilePath &key);
  void listen(uint16_t port, const std::string &host);
  void close();

  [[nodiscard]] bool isListening() const;
  [[nodiscard]] int getSessionConnections() const;

private:
  struct MethodData {
    EventMethod call;
    ExecutionModel threading;
    std::atomic<int> activeCalls{0};
  };

  struct StreamContext {
    const wtf_session_t &session;
    ServerSocket &socket;
    std::vector<uint8_t> receiveBuffer;

    StreamContext(const wtf_session_t &session, ServerSocket& socket);
    ~StreamContext();
  };

  std::mutex methodMutex;

  wtf_context_config_t contextConfig{};
  wtf_certificate_config_t certConfig{};
  wtf_server_config_t serverConfig{};

  std::unordered_map<MethodId, MethodData> unreliableMethods;
  std::unordered_map<MethodId, MethodData> reliableMethods;
  std::unordered_map<MethodId, MethodData> reliableUnidirectionalMethods;

  std::string certPath{};
  std::string keyPath{};
  std::string serverHost{};

  WebTransportContext context{nullptr, &wtf_context_destroy};
  WebTransportServer server{nullptr, &wtf_server_destroy};

  bool listening{false};
  std::atomic<int> sessionConnections{0};

  std::unordered_map<MethodId, MethodData>& getMethodHashMap(TransportType reliability);
  void addClientMethod(TransportType reliability, ExecutionModel threading, MethodId id, EventMethod method);

  void callMethod(
    std::span<const uint8_t> stream,
    const wtf_session_t &session,
    TransportType reliability,
    std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession = std::nullopt
  );

  static wtf_connection_decision_t onConnection(
    const wtf_connection_request_t* request,
    wtf_connection_response_t* response,
    void *context
  );

  static void streamCallback(const wtf_stream_event_t *event);
  static void sessionCallback(const wtf_session_event_t *session);
};

}