
#pragma once

#include <wtf.h>

#include <cstdint>
#include <string>
#include <filesystem>
#include <thread>
#include <functional>
#include <span>
#include <mutex>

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

enum class MethodRemovalScope {
  KeepMethodData,
  RemoveWithData
};

using MethodId = uint32_t;
using FilePath = std::filesystem::path;

}
using namespace types;



namespace data_sizes {

constexpr size_t KiB = 1 << 10;
constexpr size_t MiB = 1 << 20;
constexpr size_t GiB = 1 << 30;

}
using namespace data_sizes;



template<typename T>
inline constexpr bool is_char_pointer_v =
  std::is_pointer_v<std::remove_cvref_t<T>> &&
  std::is_same_v<
    std::remove_cv_t<std::remove_pointer_t<std::remove_cvref_t<T>>>,
    char
  >;

template <typename T>
concept MethodEnum =
  std::is_enum_v<T> &&
  std::is_same_v<std::underlying_type_t<T>, MethodId>;



class ClientEvent {
private:
  const std::optional<std::vector<uint8_t>> localStream;

public:
  ClientEvent(
    std::span<const uint8_t> stream,
    const wtf_session_t &session,
    TransportType reliability,
    std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
  ); // synchronous event constructor

  ClientEvent(
    std::vector<uint8_t> stream,
    const wtf_session_t &session,
    TransportType reliability,
    std::optional<std::reference_wrapper<const wtf_stream_t>> streamSession
  ); // asynchronous event constructor

  ClientEvent(const ClientEvent&) = delete;
  ClientEvent& operator=(const ClientEvent&) = delete;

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




class ServerSocket {
public:
  ServerSocket();
  ~ServerSocket();

  /// @brief Binds a new client callable method to the server socket
  ///
  /// Once bound, the function can be called remotely by clients over WebTransport,
  /// provided that the server is reachable and transport type match.
  ///
  /// The called function is provided with a const reference to an event object
  /// which serves as parameters originating from the client side.
  ///
  /// Returning a value from the function will directly cast it into relevant forms
  /// and send it back to the client before ending the call.
  ///
  /// @param reliability Corresponding data transport model of WebTransport
  /// @param threading Execution model of the callback
  /// @param id Unique identifier for the callback
  /// @param callback Callback invoked when remotely called by a client
  template <MethodEnum Enum, typename ClientMethod>
  void onClientEvent(
    const TransportType reliability,
    const ExecutionModel threading,
    const Enum id,
    ClientMethod&& callback
  ) {
    onClientEvent(
      reliability,
      threading,
      static_cast<MethodId>(id),
      std::forward<ClientMethod>(callback)
    );
  }

  /// @brief Binds a new client callable method to the server socket
  ///
  /// Once bound, the function can be called remotely by clients over WebTransport,
  /// provided that the server is reachable and transport type match.
  ///
  /// The called function is provided with a const reference to an event object
  /// which serves as parameters originating from the client side.
  ///
  /// Returning a value from the function will directly cast it into relevant forms
  /// and send it back to the client before ending the call.
  ///
  /// @param reliability Corresponding data transport model of WebTransport
  /// @param threading Execution model of the callback
  /// @param id Unique identifier for the callback
  /// @param callback Callback invoked when remotely called by a client
  template<typename ClientMethod>
    requires std::invocable<ClientMethod, ClientEvent>
  void onClientEvent(
    const TransportType reliability,
    const ExecutionModel threading,
    const MethodId id,
    ClientMethod&& callback
  ) {
    using ReturnType = std::invoke_result_t<ClientMethod, const ClientEvent&>;

    addClientMethod(
      reliability,
      threading,
      id,
      [method = std::forward<ClientMethod>(callback)](const ClientEvent& event) mutable {
        if constexpr (std::is_void_v<ReturnType>) {
          std::invoke(method, event);
        } else {
          event.send(std::invoke(method, event));
        }
      }
    );
  };

  template <MethodEnum Enum>
  void removeMethod(const Enum id, const MethodRemovalScope removalScope) {
    removeMethod(static_cast<MethodId>(id), removalScope);
  }
  void removeMethod(MethodId id, MethodRemovalScope removalScope);

  template <MethodEnum Enum>
  void removeMethodData(const Enum id) {
    removeMethodData(static_cast<MethodId>(id));
  }
  void removeMethodData(MethodId id);

  template <MethodEnum Enum>
  void setMethodStreamLimit(const Enum id, const size_t threshold) {
    setMethodStreamLimit(static_cast<MethodId>(id), threshold);
  }
  void setMethodStreamLimit(MethodId id, size_t threshold);

  void applyCertificate(const FilePath &cert, const FilePath &key);
  void listen(uint16_t port, const std::string &host);
  void close();

  [[nodiscard]] bool isListening() const;
  [[nodiscard]] int getSessionConnections() const;

private:
  using EventMethod = std::function<void(const ClientEvent&)>;

  using WebTransportServer = std::unique_ptr<
    wtf_server_t,
    decltype(&wtf_server_destroy)
  >;

  using WebTransportContext = std::unique_ptr<
    wtf_context_t,
    decltype(&wtf_context_destroy)
  >;

  struct MethodHandle {
    EventMethod call;

    TransportType reliability;
    ExecutionModel threading;

    std::atomic<int> activeCalls{0};
  };

  struct MethodData {
    size_t streamMaxThreshold{16 * MiB};
  };

  struct StreamContext {
    StreamContext(const wtf_session_t &session, ServerSocket& socket);
    ~StreamContext();

    const wtf_session_t &session;
    ServerSocket &socket;

    std::vector<uint8_t> receiveBuffer;
    size_t dataFlushThreshold{16 * MiB};
    bool allowAccumulation{true};

    std::optional<MethodId> earlyMethodId;
  };

  std::mutex methodsMutex;
  std::mutex workerMutex;

  wtf_context_config_t contextConfig{};
  wtf_certificate_config_t certConfig{};
  wtf_server_config_t serverConfig{};

  std::unordered_map<MethodId, MethodHandle> methodsMap;
  std::unordered_map<MethodId, MethodData> methodsDataMap;

  std::vector<std::jthread> workerThreads;

  std::string certPath{};
  std::string keyPath{};
  std::string serverHost{};

  WebTransportContext context{nullptr, &wtf_context_destroy};
  WebTransportServer server{nullptr, &wtf_server_destroy};

  bool listening{false};
  bool stopping{false};
  std::atomic<int> sessionConnections{0};

  void addClientMethod(TransportType reliability, ExecutionModel threading, MethodId id, const EventMethod& method);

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