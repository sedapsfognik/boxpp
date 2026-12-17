#include "generated/cpp/service/DemoService/endpoints/HttpPublicGetNotesFeed.hpp"

#include "service/DemoService.hpp"

// GET /notes/feed on the `public` HTTP server: every stored note, for a reader that can only put its key
// in the URL (a feed reader, a link). Declared in the spec with `auth: key(query access_key)`: the
// generated endpoint header checks ?access_key=… against the public server's `api_key` before this body
// runs (401 without it or with another).

BOXPP_HTTP(DemoService, DemoService& service)
{
  return Result::of(service.listNotes());
}
