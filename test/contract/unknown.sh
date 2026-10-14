# No-unknown-subject/flag sweep (.wiki/reference/ipc.md §5): every subject must reject
# a garbage flag/verb with a clean parse error, never a crash or hang, and
# an entirely unrecognized subject name must be rejected the same way.
# framing.sh already covers malformed-frame handling; this covers
# well-framed-but-semantically-bogus requests instead.

EXPECT_FAIL_CONTAINS="unknown node flag"
expect_fail "node --bogus-flag" "$SHALEC_BIN" node --bogus-flag

EXPECT_FAIL_CONTAINS="unknown desktop flag"
expect_fail "desktop --bogus-flag" "$SHALEC_BIN" desktop --bogus-flag

EXPECT_FAIL_CONTAINS="unknown monitor flag"
expect_fail "monitor --bogus-flag" "$SHALEC_BIN" monitor --bogus-flag

EXPECT_FAIL_CONTAINS="unknown query flag"
expect_fail "query --bogus-flag" "$SHALEC_BIN" query --bogus-flag

EXPECT_FAIL_CONTAINS="unknown rule flag"
expect_fail "rule --bogus-flag" "$SHALEC_BIN" rule --bogus-flag

EXPECT_FAIL_CONTAINS="unknown wm flag"
expect_fail "wm --bogus-flag" "$SHALEC_BIN" wm --bogus-flag

EXPECT_FAIL_CONTAINS="unknown scratchpad verb"
expect_fail "scratchpad bogus-verb" "$SHALEC_BIN" scratchpad bogus-verb

EXPECT_FAIL_CONTAINS="unknown event type"
expect_fail "subscribe bogus-event" "$SHALEC_BIN" subscribe bogus-event

EXPECT_FAIL_CONTAINS="unknown subject"
expect_fail "bogus-subject entirely" "$SHALEC_BIN" bogus-subject some args

# Sanity: the server is still responsive after the whole sweep of rejected
# requests, proving none of them left it wedged.
"$SHALEC_BIN" query -M >/dev/null || fail "unknown-sweep: server unresponsive after bogus-request sweep"
