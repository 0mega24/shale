# The event stream

One socket gives the full state of shale, then each change. The words are those of the
[roadmap](roadmap.md#words). How it works inside: [architecture](architecture.md#state-records).

The stream grows during stage 2. Today it has the `id`, `title` and `app_id` of each window.

## Socket

`$XDG_RUNTIME_DIR/shale-stream`, mode 0600. `SHALE_STREAM` in the environment of the session has the path.
A second shale in the same runtime folder, such as a nested `make run`, uses `shale-stream-<pid>` and
leaves the first one alone. A file that a crash left behind is replaced.

## Messages

One JSON object on each line, in valid UTF-8. An invalid byte in a title becomes U+FFFD, and a text is cut
at 2048 bytes.

```
shale:  {"type":"hello","protocol":1,"version":"0.1.0"}
client: {"type":"watch"}
shale:  {"type":"full","revision":41,"windows":{"7":{"id":7,"title":"notes","app_id":"foot"}}}
shale:  {"type":"patch","revision":42,"windows":{"7":{"id":7,"title":"mail","app_id":"foot"},"9":null}}
shale:  {"type":"error","message":"not a JSON object"}
```

- There is one map for each kind of object. The key is the id. A patch has whole objects, and `null` for one
  that is gone. So a client only sets and deletes keys.
- The id of a window stays the same for its whole life. Shale does not use it again in the same run.
- `revision` goes up by one for each turn of shale that changed something. When nothing of it belongs to the
  stream, shale sends no patch, so a client sees gaps. A patch can also repeat an object that looks the
  same, because a field changed that the stream does not have yet.

## Rules for a client

- Ignore keys and types that you do not know. A new field or kind does not raise `protocol`. A field that
  leaves or changes its meaning does.
- Do not use the order of a map. When an order matters, it is a field.
- Read all the time. A client that stops reading gets one patch later, from the state that it has to the
  newest one. States between them are lost, and shale keeps at most one unsent message for it.
- Keep both directions open. Shale closes the connection when the client closes the one that it writes to.
- An `error` comes only when the stream is broken: a line that is not a JSON object, a line longer than
  65,535 bytes, or a first message that is not `watch`. Shale then closes the connection.
- Shale takes 64 connections at once. One more gets an `error`.

Decided for the next steps: the focus will be one object of its own, not a flag on each window. A command
that fails will get a normal reply with the request id of the client, and the connection stays. A moment,
such as a finished reload, will be a message of type `moment`, because it is not state and has no place in a
combined patch.
