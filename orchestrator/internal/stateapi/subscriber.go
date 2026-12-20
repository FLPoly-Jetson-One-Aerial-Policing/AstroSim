package stateapi

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"strings"
	"sync/atomic"
	"time"
)

// Defaults for Subscriber.
const (
	// DefaultBackoffMin is the first wait before reconnecting.
	DefaultBackoffMin = 250 * time.Millisecond
	// DefaultBackoffMax caps the wait before reconnecting.
	DefaultBackoffMax = 5 * time.Second
	// DefaultStaleTimeout is how long a stream may stay silent (no event and
	// no ping) before it counts as dead. The server pings far more often.
	DefaultStaleTimeout = 45 * time.Second
	// MaxSSEBytes caps one line and one event's data, the same as the C++
	// client's kMaxSseEventBytes.
	MaxSSEBytes = 1 << 20
)

// Subscriber follows the state API's event stream (GET /v1/events) and hands
// every accepted change to Handlers. It runs for the life of the
// orchestrator and reconnects whenever the stream ends, so it works while the
// state API container is stopped or restarting.
//
// Handlers and OnSettings run on the stream goroutine, one call at a time, and
// must not block: a slow callback stalls the stream until its stale timeout
// drops it.
type Subscriber struct {
	// URL is the events endpoint, for example "http://127.0.0.1:8767/v1/events".
	URL string
	// Handlers receive the typed changes; a nil handler ignores its kind.
	Handlers Handlers
	// OnSettings, when set, receives the complete current settings whenever the
	// subscriber may have missed changes: on the first snapshot of the process,
	// on every reload, on a new epoch (after the OnStateReload handler), and on
	// a same-epoch snapshot whose revision differs from the last one seen. An
	// unchanged same-epoch reconnect does not call it. Meta carries the
	// snapshot's revision.
	OnSettings func(Settings, Meta)
	// Logger receives the subscriber's log lines; nil means slog.Default().
	Logger *slog.Logger
	// Client is the HTTP client. It must not have an overall Timeout, which
	// would cut the long-lived stream; nil means a client that ignores HTTP_PROXY.
	Client *http.Client
	// BackoffMin and BackoffMax bound the wait between reconnects; zero means
	// DefaultBackoffMin and DefaultBackoffMax.
	BackoffMin, BackoffMax time.Duration
	// StaleTimeout is the longest silence tolerated on a stream; zero means
	// DefaultStaleTimeout.
	StaleTimeout time.Duration
}

// errIncompatible marks a server whose protocol major this build cannot speak.
var errIncompatible = errors.New("incompatible protocol")

// Run follows the stream until ctx ends, then returns nil.
func (s *Subscriber) Run(ctx context.Context) error {
	log := s.Logger
	if log == nil {
		log = slog.Default()
	}
	lo, hi := s.BackoffMin, s.BackoffMax
	if lo <= 0 {
		lo = DefaultBackoffMin
	}
	if hi <= 0 {
		hi = DefaultBackoffMax
	}
	if hi < lo {
		hi = lo
	}
	run := &subscription{Subscriber: s, log: log}
	wait := lo
	for ctx.Err() == nil {
		gotSnapshot, err := run.once(ctx)
		if ctx.Err() != nil {
			return nil
		}
		switch {
		case errors.Is(err, errIncompatible):
			wait = hi
		case gotSnapshot:
			wait = lo
		}
		// A stopped stack fails every attempt: say so once, after a success,
		// and keep the repeats at Debug.
		if run.healthy {
			run.healthy = false
			log.Info("state API event stream lost; reconnecting", "err", err)
		} else {
			log.Debug("state API event stream unavailable", "err", err, "retry_in", wait)
		}
		select {
		case <-ctx.Done():
			return nil
		case <-time.After(wait):
		}
		if !errors.Is(err, errIncompatible) {
			wait = min(wait*2, hi)
		}
	}
	return nil
}

// subscription is the state that outlives one connection.
type subscription struct {
	*Subscriber
	log *slog.Logger
	// healthy is true from a received snapshot until the stream is lost.
	healthy bool
	// epoch is the epoch of the last snapshot seen, empty before the first.
	epoch string
	// warnedProtocol is the incompatible protocol already warned about.
	warnedProtocol string
	// revision is the revision of the last snapshot, reload or decoded change seen; valid once haveRevision.
	revision     uint64
	haveRevision bool
	// warnedMinor is true once a same-major peer with another minor version or schema hash was logged.
	warnedMinor bool
	// warnedKinds holds the change kinds this build does not know that were already warned about.
	warnedKinds map[string]bool
	// warnedEvents holds the event names this build does not know that were already warned about.
	warnedEvents map[string]bool
}

// once makes one connection and reads it until it ends. gotSnapshot reports
// whether the connection got as far as a valid snapshot.
func (s *subscription) once(ctx context.Context) (gotSnapshot bool, err error) {
	stale := s.StaleTimeout
	if stale <= 0 {
		stale = DefaultStaleTimeout
	}
	connCtx, cancel := context.WithCancel(ctx)
	defer cancel()
	var timedOut atomic.Bool
	timer := time.AfterFunc(stale, func() { timedOut.Store(true); cancel() })
	defer timer.Stop()

	req, err := http.NewRequestWithContext(connCtx, http.MethodGet, s.URL, nil)
	if err != nil {
		return false, err
	}
	req.Header.Set("Accept", "text/event-stream")
	client := s.Client
	if client == nil {
		client = directClient()
	}
	resp, err := client.Do(req)
	if err != nil {
		return false, staleOr(err, timedOut.Load(), stale)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return false, fmt.Errorf("status %d", resp.StatusCode)
	}

	parser := newSSEParser(MaxSSEBytes)
	buf := make([]byte, 16<<10)
	for {
		n, rerr := resp.Body.Read(buf)
		if n > 0 {
			timer.Reset(stale)
			msgs, perr := parser.feed(buf[:n])
			for _, m := range msgs {
				ok, herr := s.handle(m)
				gotSnapshot = gotSnapshot || ok
				if herr != nil {
					return gotSnapshot, herr
				}
			}
			if perr != nil {
				return gotSnapshot, perr
			}
		}
		if rerr != nil {
			if errors.Is(rerr, io.EOF) {
				rerr = errors.New("stream closed by the server")
			}
			return gotSnapshot, staleOr(rerr, timedOut.Load(), stale)
		}
	}
}

func staleOr(err error, timedOut bool, stale time.Duration) error {
	if timedOut {
		return fmt.Errorf("no data for %s", stale)
	}
	return err
}

// snapshotBody is the JSON of a snapshot or reload event.
type snapshotBody struct {
	Protocol   string          `json:"protocol"`
	SchemaHash string          `json:"schemaHash"`
	Epoch      *string         `json:"epoch"`
	Revision   *uint64         `json:"revision"`
	Settings   json.RawMessage `json:"settings"`
}

// changeBody is the JSON of a change event.
type changeBody struct {
	Kind     string          `json:"kind"`
	Payload  json.RawMessage `json:"payload"`
	Revision uint64          `json:"revision"`
	Source   string          `json:"source"`
}

// handle processes one event. It returns ok=true for a valid snapshot, and an
// error when the connection should be dropped.
func (s *subscription) handle(m sseMessage) (snapshot bool, err error) {
	switch m.event {
	case "snapshot", "reload":
		var b snapshotBody
		if err := json.Unmarshal([]byte(m.data), &b); err != nil {
			return false, fmt.Errorf("%s event: %w", m.event, err)
		}
		major, minor, ok := ParseProtocol(b.Protocol)
		if !ok || major != ProtocolMajor {
			if s.warnedProtocol != b.Protocol {
				s.warnedProtocol = b.Protocol
				s.log.Warn("the state API speaks an incompatible protocol; ignoring it",
					"protocol", b.Protocol, "expected", fmt.Sprintf("%d.x", ProtocolMajor))
			}
			return false, errIncompatible
		}
		s.warnedProtocol = ""
		if (minor != ProtocolMinor || b.SchemaHash != SchemaHash) && !s.warnedMinor {
			s.warnedMinor = true
			s.log.Warn("the state API differs from this build in minor version or schema; continuing",
				"protocol", b.Protocol, "expected", Protocol, "schemaHash", b.SchemaHash, "expectedSchemaHash", SchemaHash)
		}
		if b.Epoch == nil || *b.Epoch == "" || b.Revision == nil {
			return false, fmt.Errorf("%s event needs a non-empty epoch and a revision", m.event)
		}
		epoch, revision := *b.Epoch, *b.Revision
		// A server on another minor version may add or lack sections and fields.
		settings, err := DecodeSettingsLenient(b.Settings)
		if err != nil {
			return false, fmt.Errorf("%s event settings: %w", m.event, err)
		}
		meta := Meta{Revision: revision}
		// resync reports whether the subscriber may have missed changes since the last event it handled.
		resync := !s.haveRevision || s.revision != revision
		s.revision, s.haveRevision = revision, true
		if m.event == "snapshot" {
			s.healthy = true
			if s.epoch != "" && s.epoch != epoch {
				// The state API restarted: its settings may differ from
				// anything seen so far, so this is a reload, not a snapshot.
				s.log.Info("state API restarted; treating it as a reload", "epoch", epoch, "previous_epoch", s.epoch, "revision", revision)
				s.epoch = epoch
				s.Handlers.Dispatch(StateReload{}, meta)
				s.deliver(settings, meta)
				return true, nil
			}
			s.epoch = epoch
			s.log.Debug("state API snapshot", "revision", revision, "epoch", epoch)
			if resync {
				s.deliver(settings, meta)
			}
			return true, nil
		}
		s.log.Debug("state API reload", "revision", revision, "epoch", epoch)
		s.Handlers.Dispatch(StateReload{}, meta)
		s.deliver(settings, meta)
		return false, nil
	case "change":
		var b changeBody
		if err := json.Unmarshal([]byte(m.data), &b); err != nil {
			s.log.Warn("ignoring an unreadable state API change", "err", err)
			return false, nil
		}
		change, err := DecodeChangeLenient(b.Kind, b.Payload)
		if errors.Is(err, ErrUnknownKind) {
			// A newer minor version may add kinds; this build ignores them.
			if !s.warnedKinds[b.Kind] {
				if s.warnedKinds == nil {
					s.warnedKinds = map[string]bool{}
				}
				s.warnedKinds[b.Kind] = true
				s.log.Warn("ignoring a state API change of a kind this build does not know", "kind", b.Kind, "revision", b.Revision)
			}
			return false, nil
		}
		if err != nil {
			s.log.Warn("ignoring an invalid state API change", "kind", b.Kind, "revision", b.Revision, "err", err)
			return false, nil
		}
		s.revision, s.haveRevision = b.Revision, true
		meta := Meta{Revision: b.Revision, Source: b.Source}
		s.log.Debug("state API change", "kind", b.Kind, "revision", b.Revision, "source", b.Source)
		s.Handlers.Dispatch(change, meta)
		return false, nil
	default:
		// A newer minor version may add events; this build ignores them.
		if !s.warnedEvents[m.event] {
			if s.warnedEvents == nil {
				s.warnedEvents = map[string]bool{}
			}
			s.warnedEvents[m.event] = true
			s.log.Warn("ignoring a state API event this build does not know", "event", m.event)
		}
		return false, nil
	}
}

// maxProtocolDigits bounds each number of a protocol version, like the C++ check_protocol.
const maxProtocolDigits = 9

// ParseProtocol splits a "major.minor" protocol version. Each part is one to nine decimal digits and nothing
// else; ok is false for anything malformed, which callers treat as incompatible.
func ParseProtocol(protocol string) (major, minor int, ok bool) {
	head, tail, found := strings.Cut(protocol, ".")
	if !found {
		return 0, 0, false
	}
	major, okMajor := parseDigits(head)
	minor, okMinor := parseDigits(tail)
	return major, minor, okMajor && okMinor
}

func parseDigits(text string) (int, bool) {
	if text == "" || len(text) > maxProtocolDigits {
		return 0, false
	}
	n := 0
	for _, c := range text {
		if c < '0' || c > '9' {
			return 0, false
		}
		n = n*10 + int(c-'0')
	}
	return n, true
}

// deliver hands the current settings to OnSettings, if set.
func (s *subscription) deliver(settings Settings, meta Meta) {
	if s.OnSettings != nil {
		s.OnSettings(settings, meta)
	}
}

// ProtocolMajorOf returns the major part of a "major.minor" protocol version, and false if it is malformed.
func ProtocolMajorOf(protocol string) (int, bool) {
	major, _, ok := ParseProtocol(protocol)
	return major, ok
}

// sseMessage is one server-sent event.
type sseMessage struct {
	event, id, data string
}

// sseParser incrementally parses a server-sent event stream. It accepts
// CRLF, CR and LF line endings, comments, multi-line data and input split at
// any byte.
type sseParser struct {
	max     int
	line    []byte
	cur     sseMessage
	hasData bool
	sawCR   bool
}

func newSSEParser(max int) *sseParser { return &sseParser{max: max} }

// errSSETooLong marks a line or event over the cap.
var errSSETooLong = errors.New("server-sent event too long")

// feed consumes chunk and returns the events it completed. After an error the
// stream is broken and the parser must be dropped.
func (p *sseParser) feed(chunk []byte) ([]sseMessage, error) {
	var out []sseMessage
	for _, b := range chunk {
		if p.sawCR {
			p.sawCR = false
			if b == '\n' {
				continue
			}
		}
		switch b {
		case '\r':
			p.sawCR = true
			fallthrough
		case '\n':
			m, ok, err := p.endLine()
			if err != nil {
				return out, err
			}
			if ok {
				out = append(out, m)
			}
		default:
			p.line = append(p.line, b)
			if len(p.line) > p.max {
				return out, errSSETooLong
			}
		}
	}
	return out, nil
}

func (p *sseParser) endLine() (sseMessage, bool, error) {
	line := string(p.line)
	p.line = p.line[:0]
	if line == "" {
		m, ok := p.cur, p.hasData
		p.cur, p.hasData = sseMessage{}, false
		return m, ok, nil
	}
	if line[0] == ':' {
		return sseMessage{}, false, nil
	}
	field, value, _ := strings.Cut(line, ":")
	value = strings.TrimPrefix(value, " ")
	switch field {
	case "event":
		p.cur.event = value
	case "id":
		p.cur.id = value
	case "data":
		if p.hasData {
			p.cur.data += "\n"
		}
		p.cur.data += value
		p.hasData = true
		if len(p.cur.data) > p.max {
			return sseMessage{}, false, errSSETooLong
		}
	}
	return sseMessage{}, false, nil
}

// directClient returns a client that never uses a proxy: the state API is a local container, and a proxy set in
// the environment must not capture the stream. It has no overall timeout.
func directClient() *http.Client {
	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.Proxy = nil
	return &http.Client{Transport: transport}
}
