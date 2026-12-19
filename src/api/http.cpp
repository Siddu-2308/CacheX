#include "cachex/server.hpp"
#include <arpa/inet.h>
#include <sstream>
#include <unistd.h>

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
using namespace cachex;
using Json = nlohmann::json;
namespace http = boost::beast::http;
namespace {
Json jsonReply(const Reply &reply) {
  if (reply.kind == Reply::nil)
    return nullptr;
  if (reply.kind == Reply::error)
    return Json{{"error", reply.value}};
  if (reply.kind == Reply::array) {
    Json items = Json::array();
    for (auto &e : reply.items)
      items.push_back(jsonReply(e));
    return items;
  }
  if (reply.kind == Reply::integer)
    return number(reply.value);
  return reply.value;
}

using Request = http::request<http::string_body>;
using Response = http::response<http::string_body>;

void fail(Response &response, http::status status, const std::string &reason) {
  response.result(status);
  response.body() = Json{{"error", reason}}.dump();
}

bool canSnapshot(int fd, const Request &request) {
  // A container bridge may change the peer address. Only an explicit token
  // can authorize a non-loopback peer to request an expensive checkpoint.
  sockaddr_in peer{};
  socklen_t size = sizeof peer;
  bool local = !getpeername(fd, (sockaddr *)&peer, &size) &&
               peer.sin_family == AF_INET &&
               (ntohl(peer.sin_addr.s_addr) >> 24) == 127;
  const char *secret = getenv("CACHEX_ADMIN_TOKEN");
  return local || (secret && *secret && request["X-Admin-Token"] == secret);
}

void handleCommand(int fd, Engine &engine, const Request &request,
                   const std::string &path, Response &response) {
  // A custom header prevents cross-origin simple requests. CORS is disabled.
  std::string host(request[http::field::host]);
  auto colon = host.find(':');
  host = host.substr(0, colon);
  bool trusted = host == "localhost" || host == "127.0.0.1";
  if (!trusted || request["X-CacheX"] != "console")
    return fail(response, http::status::forbidden, "local console required");
  try {
    if (path == "/api/batch") {
      auto batch = Json::parse(request.body()).get<std::vector<Args>>();
      if (batch.size() > 1024)
        throw std::invalid_argument("batch too large");
      response.body() =
          jsonReply(engine.batch(batch))
              .dump(-1, ' ', false, Json::error_handler_t::replace);
    } else {
      Args args = Json::parse(request.body()).get<Args>();
      if (args.empty())
        throw std::invalid_argument("empty command");
      if (args[0] == "SNAPSHOT") {
        if (!canSnapshot(fd, request))
          fail(response, http::status::forbidden,
               "snapshot needs a loopback peer or admin token");
        else {
          engine.snapshot();
          response.body() = "\"OK\"";
        }
      } else
        response.body() =
            jsonReply(engine.execute(args))
                .dump(-1, ' ', false, Json::error_handler_t::replace);
    }
  } catch (const std::exception &e) {
    fail(response, http::status::bad_request, e.what());
  }
}

void serveAsset(std::string path, Response &response) {
  if (path == "/")
    path = "/index.html";
  if (path.find("..") != path.npos ||
      path.find_first_not_of(
          "/._-"
          "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") !=
          path.npos)
    fail(response, http::status::bad_request, "invalid path");
  else {
    const char *root = getenv("CACHEX_WEB");
    std::ifstream file(std::string(root ? root : "frontend/dist") + path,
                       std::ios::binary);
    if (!file)
      fail(response, http::status::not_found, "asset unavailable");
    else {
      response.set(http::field::content_type,
                   path.ends_with(".js")    ? "text/javascript"
                   : path.ends_with(".css") ? "text/css"
                                            : "text/html");
      response.body().assign(std::istreambuf_iterator<char>(file), {});
    }
  }
}
} // namespace
void cachex::httpSession(int fd, char first, Engine &engine) {
  http::request_parser<http::string_body> parser;
  parser.body_limit(1048576);
  parser.eager(true);
  std::string buffered(1, first);
  // TCP can split an HTTP request anywhere. Keep bytes Beast has yet to
  // consume.
  while (!parser.is_done()) {
    boost::system::error_code ec;
    auto consumed = parser.put(boost::asio::buffer(buffered), ec);
    buffered.erase(0, consumed);
    if (ec && ec != http::error::need_more) {
      writeResponse(fd, "HTTP/1.1 400 Bad Request\r\nConnection: "
                        "close\r\nContent-Length: 0\r\n\r\n");
      return;
    }
    if (!parser.is_done()) {
      char part[4096];
      auto n = read(fd, part, sizeof part);
      if (n <= 0)
        return;
      buffered.append(part, n);
    }
  }
  auto request = parser.release();
  std::string path(request.target());
  path = path.substr(0, path.find('?'));
  http::response<http::string_body> response(http::status::ok, 11);
  response.set(http::field::content_type, "application/json");
  if (request.method() == http::verb::post &&
      (path == "/api/command" || path == "/api/batch")) {
    handleCommand(fd, engine, request, path, response);
  } else if (request.method() == http::verb::get && path == "/api/status") {
    auto info = engine.execute({"INFO"});
    response.body() = Json{{"info", jsonReply(info)},
                           {"clients", clients.load()},
                           {"persistent", true},
                           {"logs", engine.activity()}}
                          .dump();
  } else if (request.method() == http::verb::get) {
    serveAsset(path, response);
  } else
    fail(response, http::status::not_found, "unknown route");
  response.prepare_payload();
  std::ostringstream output;
  output << response;
  writeResponse(fd, output.str());
}
