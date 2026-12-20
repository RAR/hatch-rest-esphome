// The Hatch's own web page on the device: the web server's task. Which request is answered at all (its Host, the
// page's password), the page itself, a recording as it comes in, and the one way to the main loop. Nothing of the
// Hatch is touched here but the card, for a recording's bytes.
#include "hatch_web.h"
#ifdef USE_ESP32

#include "page_gz.h"
#include "esphome/components/wifi/wifi_component.h"
#include "esphome/core/application.h"
#ifdef USE_CAPTIVE_PORTAL
#include "esphome/components/captive_portal/captive_portal.h"
#endif
#include <esp_http_server.h>
#include <cstring>
#ifdef USE_HATCH_WEB_SETUP
#include <lwip/sockets.h>
#endif

namespace esphome::hatch_web {
// ---------- the web server's task ----------
static constexpr uint32_t ANSWER_WAIT_MS = 8000;
static std::string path_of(AsyncWebServerRequest *request, std::string *query = nullptr) {
  const char *uri = static_cast<httpd_req_t *>(*request)->uri;
  const char *mark = std::strchr(uri, '?');
  if (query != nullptr) *query = mark != nullptr ? std::string(mark + 1) : std::string();
  return mark != nullptr ? std::string(uri, mark - uri) : std::string(uri);
}
// Whether the request came over the Hatch's own network (the set-up Wi-Fi, travel mode's page network) and not
// over the home Wi-Fi: by the address it was sent to.
static bool on_own_network(AsyncWebServerRequest *request) {
#ifdef USE_HATCH_WEB_SETUP
  sockaddr_in local{};
  socklen_t size = sizeof(local);
  const int fd = httpd_req_to_sockfd(static_cast<httpd_req_t *>(*request));
  if (getsockname(fd, reinterpret_cast<sockaddr *>(&local), &size) != 0 || local.sin_family != AF_INET)
    return false;
  const auto ip = wifi::global_wifi_component->wifi_soft_ap_ip();
  return ip.is_set() && ip.is_ip4() && static_cast<ip4_addr_t>(ip).addr == local.sin_addr.s_addr;
#else
  (void) request;
  return false;
#endif
}
// An answer with the status it is meant to have. (The web server's own send() knows a handful of statuses and
// sends every other one as 500.)
static void send_reply(AsyncWebServerRequest *request, int status, const char *body, size_t length, const char *type = nullptr) {
  if (type == nullptr) type = "application/json";
  const char *line = "500 Internal Server Error";
  switch (status) {
    case 200: line = "200 OK"; break;
    case 400: line = "400 Bad Request"; break;
    case 403: line = "403 Forbidden"; break;
    case 404: line = "404 Not Found"; break;
    case 409: line = "409 Conflict"; break;
    case 415: line = "415 Unsupported Media Type"; break;
    case 503: line = "503 Service Unavailable"; break;
    default: break;
  }
  httpd_req_t *raw = *request;
  httpd_resp_set_status(raw, line);
  httpd_resp_set_type(raw, type);
  httpd_resp_send(raw, body, static_cast<ssize_t>(length));
}
static void send_reply(AsyncWebServerRequest *request, const Reply &reply) { send_reply(request, reply.status, reply.body.data(), reply.body.size(), reply.type); }
// The page as this firmware has it, for a browser that already holds a copy: "the one you have".
static const char PAGE_TAG[] = "\"" HATCH_PAGE_ETAG "\"";

// ---- a recording coming in (POST /api/upload) ----
static bool is_upload(AsyncWebServerRequest *request) {
  const char *uri = static_cast<httpd_req_t *>(*request)->uri;
  return request->method() == HTTP_POST && std::strncmp(uri, "/api/upload", 11) == 0 && (uri[11] == 0 || uri[11] == '?');
}
// One request to the main loop, and its answer.
Reply HatchWeb::ask_(Request &&request) {
  auto *job = new Job();  // NOLINT(cppcoreguidelines-owning-memory)
  job->request = std::move(request);
  job->done = xSemaphoreCreateBinary();
  if (job->done == nullptr || xQueueSend(this->queue_, &job, pdMS_TO_TICKS(500)) != pdTRUE) {
    delete job;
    return internal::fail("The Hatch is busy", 503);
  }
  if (xSemaphoreTake(job->done, pdMS_TO_TICKS(ANSWER_WAIT_MS)) != pdTRUE) {
    uint8_t waiting = 0;
    if (job->state.compare_exchange_strong(waiting, 2)) return internal::fail("The Hatch is busy", 503);  // the loop frees it
    xSemaphoreTake(job->done, portMAX_DELAY);
  }
  Reply reply = std::move(job->reply);
  delete job;
  return reply;
}
// The one place that decides whether a request is answered at all (handleRequest() for every request, and
// take_upload_() before the first byte of a recording is taken): it must name the Hatch itself, and give the page's
// password where one is asked for (access.h: host_allowed, sign_in).
HatchWeb::Auth HatchWeb::auth_(AsyncWebServerRequest *request, bool on_ap, bool *signed_in) {
  if (signed_in != nullptr) *signed_in = false;
  const auto host = request->get_header("Host");
  const auto &name = App.get_name();
  if (host.has_value() && !access::host_allowed(*host, std::string_view(name.c_str(), name.size()))) return Auth::WRONG_HOST;
#ifdef USE_WEBSERVER_AUTH
  BrowserPassword saved;
  {
    std::lock_guard lock(this->password_mutex_);
    saved = this->saved_password_;
  }
  switch (access::sign_in(saved.value[0] != 0, this->first_login_password_ != nullptr, this->password_ != nullptr, on_ap)) {
    case access::SignIn::NONE: break;
    case access::SignIn::SET_UP_NETWORK_FIRST: return Auth::SET_UP_NETWORK_FIRST;
    case access::SignIn::SAVED:
      if (!request->authenticate("hatch", saved.value)) return Auth::SIGN_IN;
      if (signed_in != nullptr) *signed_in = true;
      break;
    case access::SignIn::BUILT:
      if (!request->authenticate("hatch", this->password_)) return Auth::SIGN_IN;
      break;
  }
#else
  (void) on_ap;
#endif
  return Auth::OK;
}
// The pieces of the file, in order, as the web server reads them (1460 bytes at a time). With the first, the main
// loop is asked whether the recording can be taken and under which name; each piece then goes straight to the card
// from here (through sd_cache, which buffers them into 8 KB writes): handing 35,000 pieces to the main loop one
// pass at a time would take ten minutes for a file this takes one for. Nothing is taken from someone not signed
// in, nor from a page of another site: a browser sends this content type across sites only after asking the Hatch,
// which never agrees.
void HatchWeb::take_upload_(AsyncWebServerRequest *request, const uint8_t *data, size_t len, size_t index, size_t total) {
  if (index == 0) {
    Request about;
    about.post = true;
    about.path = path_of(request, &about.query);
    if (this->up_ == Up::TAKING) {
      // One whose phone went away part-way. (The server takes one request at a time, so it cannot be still coming.)
      Request gone = about;
      gone.upload = UploadStep::GIVE_UP;
      this->ask_(std::move(gone));
    }
    this->up_ = Up::REFUSED;
    this->up_received_ = 0;
    this->up_total_ = total;
    const bool on_ap = on_own_network(request);
    const auto type = request->get_header("Content-Type");
    if (!type.has_value() || (*type).rfind("application/octet-stream", 0) != 0) {
      this->up_reply_ = internal::fail("Send the file itself", 415);
      return;
    }
    if (this->auth_(request, on_ap) != Auth::OK) {
      this->up_reply_ = internal::fail("Sign in first", 403);
      return;
    }
    about.setup = on_ap;
    about.upload = UploadStep::BEGIN;
    about.upload_bytes = total;
    this->up_reply_ = this->ask_(std::move(about));
    if (this->up_reply_.status != 200) return;
    this->up_ = Up::TAKING;
  }
  if (this->up_ != Up::TAKING) return;
#ifdef USE_HATCH_WEB_CARD
  const std::string error = this->source_->recording_write(data, len);
  const int status = error == sd_cache::recordings::FORMATS ? 415 : 500;
#else
  const std::string error = "This Hatch cannot take recordings";  // (not reached: without a card the begin is refused)
  const int status = 500;
#endif
  if (!error.empty()) {  // (nothing of it is left on the card)
    this->up_ = Up::FAILED;
    this->up_reply_ = internal::fail(error.c_str(), status);
    return;
  }
  this->up_received_ += len;
}
// All of the request has been read (or it had no body at all): the recording gets its name, or the reason goes back.
void HatchWeb::answer_upload_(AsyncWebServerRequest *request) {
  const Up was = this->up_;
  this->up_ = Up::NONE;
  Reply reply;
  if (request->contentLength() == 0) {
    reply = internal::fail("That file is empty");
  } else if (was == Up::NONE) {
    reply = internal::fail("Send the file itself", 415);  // a form: its body never came through handleBody()
  } else if (was != Up::TAKING) {
    reply = std::move(this->up_reply_);
  } else {
    Request end;
    end.post = true;
    end.path = "/api/upload";
    const bool whole = this->up_received_ == this->up_total_;
    end.upload = whole ? UploadStep::FINISH : UploadStep::GIVE_UP;
    reply = this->ask_(std::move(end));
    if (!whole) reply = internal::fail("The upload ended early");
    this->up_stack_left_ = static_cast<uint32_t>(uxTaskGetStackHighWaterMark(nullptr)) | 1u;
  }
  this->up_reply_ = Reply{};
  send_reply(request, reply);
}

bool HatchWeb::canHandle(AsyncWebServerRequest *request) const {
#ifdef USE_CAPTIVE_PORTAL
  // While the Hatch offers its own Wi-Fi to be set up, every page is that set-up page.
  if (captive_portal::global_captive_portal != nullptr && captive_portal::global_captive_portal->is_active()) return false;
#endif
  const auto method = request->method();
  if (method != HTTP_GET && method != HTTP_POST) return false;
  const std::string path = path_of(request);
  if (method == HTTP_GET && (path == "/" || path == "/index.html")) return true;
  // On the Hatch's own Wi-Fi every other address leads to the page (a phone's "is this the internet?" check).
  if (method == HTTP_GET && path.rfind("/api/", 0) != 0 && on_own_network(request)) return true;
  return path.rfind("/api/", 0) == 0;
}

void HatchWeb::handleBody(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
  if (is_upload(request)) {
    this->take_upload_(request, data, len, index, total);
    return;
  }
  if (index == 0) {
    this->body_.clear();
    this->body_too_long_ = total > limits::BODY_MAX;
  }
  if (!this->body_too_long_) this->body_.append(reinterpret_cast<const char *>(data), len);
}

void HatchWeb::handleRequest(AsyncWebServerRequest *request) {
  Request ask;
  ask.path = path_of(request, &ask.query);
  ask.post = request->method() == HTTP_POST;
  ask.setup = on_own_network(request);
  const bool root = !ask.post && (ask.path == "/" || ask.path == "/index.html");
  const bool api = ask.path.rfind("/api/", 0) == 0;
  // What came with this request, taken now: the next one starts clean whatever happens below.
  std::string body = std::move(this->body_);
  const bool too_long = this->body_too_long_ || request->contentLength() > limits::BODY_MAX;
  this->body_.clear();
  this->body_too_long_ = false;
  const Auth auth = this->auth_(request, ask.setup, &ask.signed_in);
  // On the Hatch's own network every address but the page's own leads to the page: a phone that joins asks for
  // some address of its maker's to see whether this is the internet, and opens what it is sent to.
  if (ask.setup && !ask.post && !api && (!root || auth == Auth::WRONG_HOST)) {
    request->redirect("http://192.168.4.1/");
    return;
  }
  switch (auth) {
    case Auth::OK:
      break;
    case Auth::WRONG_HOST:
      // Asked for under a name that is not the Hatch's: some other site's page, pointed here.
      if (root) send_reply(request, 403, "Open the Hatch by its own address.", sizeof("Open the Hatch by its own address.") - 1, "text/plain");
      else send_reply(request, 403, "{\"ok\":false,\"error\":\"Open the Hatch by its own address\"}", sizeof("{\"ok\":false,\"error\":\"Open the Hatch by its own address\"}") - 1);
      return;
    case Auth::SET_UP_NETWORK_FIRST:
      if (root) send_reply(request, 403, "Open the Hatch setup network to set its browser password.", sizeof("Open the Hatch setup network to set its browser password.") - 1, "text/plain");
      else send_reply(request, 403, "{\"ok\":false,\"error\":\"Open the Hatch setup network first\"}", sizeof("{\"ok\":false,\"error\":\"Open the Hatch setup network first\"}") - 1);
      return;
    case Auth::SIGN_IN:
#ifdef USE_WEBSERVER_AUTH
      request->requestAuthentication();
#endif
      return;
  }
  if (root) {
    // The page is the same until the firmware is another one: a browser that has it is told so, and loads nothing.
    httpd_req_t *raw = *request;
    const auto have = request->get_header("If-None-Match");
    if (have.has_value() && access::etag_matches(*have, HATCH_PAGE_ETAG)) {
      httpd_resp_set_status(raw, "304 Not Modified");
      httpd_resp_set_hdr(raw, "ETag", PAGE_TAG);
      httpd_resp_set_hdr(raw, "Cache-Control", "no-cache");
      httpd_resp_send(raw, nullptr, 0);
      return;
    }
    auto *response = request->beginResponse(200, "text/html; charset=utf-8", PAGE_GZ, PAGE_GZ_SIZE);
    response->addHeader("Content-Encoding", "gzip");
    response->addHeader("Cache-Control", "no-cache");
    response->addHeader("ETag", PAGE_TAG);
    request->send(response);
    return;
  }
  if (ask.post && ask.path == "/api/upload") {
    this->answer_upload_(request);
    return;
  }
  if (ask.post) {
    // Only JSON, and said to be JSON: a page on some other site can make a browser send a plain form or text here,
    // but not this content type without the Hatch agreeing first (which it never does).
    const auto type = request->get_header("Content-Type");
    if (!type.has_value() || !internal::json_content_type(*type)) {
      send_reply(request, 415, "{\"ok\":false,\"error\":\"Send JSON\"}", sizeof("{\"ok\":false,\"error\":\"Send JSON\"}") - 1);
      return;
    }
    if (too_long) {
      send_reply(request, 400, "{\"ok\":false,\"error\":\"That request is too long\"}", sizeof("{\"ok\":false,\"error\":\"That request is too long\"}") - 1);
      return;
    }
    ask.body = std::move(body);
  }
  // To the main loop and back: nothing of the Hatch is touched on this task.
  const Reply reply = this->ask_(std::move(ask));
  send_reply(request, reply);
}

}  // namespace esphome::hatch_web
#endif  // USE_ESP32
