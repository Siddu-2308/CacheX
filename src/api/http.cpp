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
Json jsonReply(const Reply &r) {
  if (r.kind == Reply::nil)
    return nullptr;
  if (r.kind == Reply::error)
    return Json{{"error", r.value}};
  if (r.kind == Reply::array) {
    Json a = Json::array();
    for (auto &e : r.items)
      a.push_back(jsonReply(e));
    return a;
  }
  if (r.kind == Reply::integer)
    return number(r.value);
  return r.value;
}
} // namespace
void cachex::httpSession(int fd, char first, Engine &engine) {
  http::request_parser<http::string_body> parser;
  parser.body_limit(1048576);
  parser.eager(true);
  std::string buffered(1, first);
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
  auto req = parser.release();
  std::string path(req.target());
  path = path.substr(0, path.find('?'));
  http::response<http::string_body> res(http::status::ok, 11);
  auto fail = [&](http::status status, std::string reason) {
    res.result(status);
    res.body() = Json{{"error", reason}}.dump();
  };
  res.set(http::field::content_type, "application/json");
  if (req.method() == http::verb::post &&
      (path == "/api/command" || path == "/api/batch")) {
    // A custom header prevents cross-origin simple requests; CORS is disabled.
    std::string host(req[http::field::host]);
    auto colon = host.find(':');
    host = host.substr(0, colon);
    bool trusted = host == "localhost" || host == "127.0.0.1";
    if (!trusted || req["X-CacheX"] != "console")
      fail(http::status::forbidden, "local console required");
    else
      try {
        if (path == "/api/batch") {
          auto batch = Json::parse(req.body()).get<std::vector<Args>>();
          if (batch.size() > 1024)
            throw std::invalid_argument("batch too large");
          res.body() =
              jsonReply(engine.batch(batch))
                  .dump(-1, ' ', false, Json::error_handler_t::replace);
        } else {
          Args a = Json::parse(req.body()).get<Args>();
          if (a.empty())
            throw std::invalid_argument("empty command");
          if (a[0] == "SNAPSHOT") {
            sockaddr_in peer{};
            socklen_t size = sizeof peer;
            bool local = !getpeername(fd, (sockaddr *)&peer, &size) &&
                         peer.sin_family == AF_INET &&
                         (ntohl(peer.sin_addr.s_addr) >> 24) == 127;
            const char *secret = getenv("CACHEX_ADMIN_TOKEN");
            if (!local &&
                !(secret && *secret && req["X-Admin-Token"] == secret))
              fail(http::status::forbidden,
                   "snapshot needs a loopback peer or admin token");
            else {
              engine.snapshot();
              res.body() = "\"OK\"";
            }
          } else
            res.body() =
                jsonReply(engine.execute(a))
                    .dump(-1, ' ', false, Json::error_handler_t::replace);
        }
      } catch (const std::exception &e) {
        fail(http::status::bad_request, e.what());
      }
  } else if (req.method() == http::verb::get && path == "/api/status") {
    auto info = engine.execute({"INFO"});
    res.body() = Json{{"info", jsonReply(info)},
                      {"clients", clients.load()},
                      {"persistent", true},
                      {"logs", engine.activity()}}
                     .dump();
  } else if (req.method() == http::verb::get) {
    if (path == "/")
      path = "/index.html";
    if (path.find("..") != path.npos ||
        path.find_first_not_of(
            "/._-"
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") !=
            path.npos)
      fail(http::status::bad_request, "invalid path");
    else {
      const char *root = getenv("CACHEX_WEB");
      std::ifstream file(std::string(root ? root : "frontend/dist") + path,
                         std::ios::binary);
      if (!file)
        fail(http::status::not_found, "asset unavailable");
      else {
        res.set(http::field::content_type,
                path.ends_with(".js")    ? "text/javascript"
                : path.ends_with(".css") ? "text/css"
                                         : "text/html");
        res.body().assign(std::istreambuf_iterator<char>(file), {});
      }
    }
  } else
    fail(http::status::not_found, "unknown route");
  res.prepare_payload();
  std::ostringstream output;
  output << res;
  writeResponse(fd, output.str());
}
