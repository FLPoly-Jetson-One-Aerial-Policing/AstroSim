package stateapi

import (
	"bytes"
	"context"
	"encoding/json"
	"fmt"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"
)

// compact returns a golden file as one line of JSON, as the server sends it.
func compact(t *testing.T, name string) string {
	t.Helper()
	var b bytes.Buffer
	if err := json.Compact(&b, readGolden(t, name)); err != nil {
		t.Fatal(err)
	}
	return b.String()
}

func frame(event, id, data string) string {
	return fmt.Sprintf("event: %s\nid: %s\ndata: %s\n\n", event, id, data)
}

func snapshotFrame(t *testing.T) string { return frame("snapshot", "0", compact(t, "snapshot.json")) }

func changeFrame(t *testing.T) string {
	return frame("change", "8", compact(t, "event.change.map.set.json"))
}

// logBuf is a goroutine-safe log sink.
type logBuf struct {
	mu sync.Mutex
	b  bytes.Buffer
}

func (l *logBuf) Write(p []byte) (int, error) {
	l.mu.Lock()
	defer l.mu.Unlock()
	return l.b.Write(p)
}

func (l *logBuf) lines(level string) []string {
	l.mu.Lock()
	defer l.mu.Unlock()
	var out []string
	for _, ln := range strings.Split(l.b.String(), "\n") {
		if strings.Contains(ln, "level="+level+" ") {
			out = append(out, ln)
		}
	}
	return out
}

func newLogger() (*slog.Logger, *logBuf) {
	lb := &logBuf{}
	return slog.New(slog.NewTextHandler(lb, &slog.HandlerOptions{Level: slog.LevelDebug})), lb
}

type received struct {
	mu      sync.Mutex
	maps    []MapSet
	metas   []Meta
	reloads []Meta
	ch      chan struct{}
}

func newReceived() *received { return &received{ch: make(chan struct{}, 100)} }

func (r *received) handlers() Handlers {
	return Handlers{
		OnMapSet: func(m MapSet, meta Meta) {
			r.mu.Lock()
			r.maps = append(r.maps, m)
			r.metas = append(r.metas, meta)
			r.mu.Unlock()
			r.ch <- struct{}{}
		},
		OnStateReload: func(_ StateReload, meta Meta) {
			r.mu.Lock()
			r.reloads = append(r.reloads, meta)
			r.mu.Unlock()
			r.ch <- struct{}{}
		},
	}
}

func (r *received) wait(t *testing.T) {
	t.Helper()
	select {
	case <-r.ch:
	case <-time.After(5 * time.Second):
		t.Fatal("handler not called")
	}
}

func start(t *testing.T, s *Subscriber) (cancel func() error) {
	t.Helper()
	ctx, c := context.WithCancel(context.Background())
	done := make(chan error, 1)
	go func() { done <- s.Run(ctx) }()
	return func() error {
		c()
		select {
		case err := <-done:
			return err
		case <-time.After(5 * time.Second):
			t.Fatal("Run did not return after cancel")
			return nil
		}
	}
}

// sseServer serves each connection with serve(n, w, r) where n counts from 1.
func sseServer(t *testing.T, serve func(n int, w http.ResponseWriter, r *http.Request)) (*httptest.Server, *atomic.Int32) {
	t.Helper()
	var n atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/event-stream")
		w.WriteHeader(http.StatusOK)
		w.(http.Flusher).Flush()
		serve(int(n.Add(1)), w, r)
	}))
	t.Cleanup(srv.Close)
	return srv, &n
}

func write(w http.ResponseWriter, s string) {
	_, _ = w.Write([]byte(s))
	w.(http.Flusher).Flush()
}

func hold(r *http.Request) { <-r.Context().Done() }

func TestSubscriberDispatchesTypedChange(t *testing.T) {
	srv, _ := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t)+": ping\n\n"+changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	if err := stop(); err != nil {
		t.Errorf("Run = %v, want nil", err)
	}
	if len(rcv.maps) != 1 || rcv.maps[0].Value.ID != "campus" {
		t.Errorf("maps = %+v", rcv.maps)
	}
	if rcv.metas[0] != (Meta{Revision: 8, Source: "golden"}) {
		t.Errorf("meta = %+v", rcv.metas[0])
	}
	if got := lb.lines("DEBUG"); !hasLine(got, "kind=map.set", "revision=8", "source=golden") {
		t.Errorf("no debug line for the change in %v", got)
	}
}

func hasLine(lines []string, parts ...string) bool {
outer:
	for _, ln := range lines {
		for _, p := range parts {
			if !strings.Contains(ln, p) {
				continue outer
			}
		}
		return true
	}
	return false
}

func TestSubscriberWithoutHandlersLogsChangeAtDebug(t *testing.T) {
	srv, _ := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t)+changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Logger: log})
	deadline := time.Now().Add(5 * time.Second)
	for !hasLine(lb.lines("DEBUG"), "kind=map.set") && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	_ = stop()
	if !hasLine(lb.lines("DEBUG"), "kind=map.set", "revision=8", "source=golden") {
		t.Errorf("log = %q", lb.b.String())
	}
}

func TestSubscriberSplitChunksAndLineEndings(t *testing.T) {
	for name, conv := range map[string]func(string) string{
		"LF":   func(s string) string { return s },
		"CRLF": func(s string) string { return strings.ReplaceAll(s, "\n", "\r\n") },
		"CR":   func(s string) string { return strings.ReplaceAll(s, "\n", "\r") },
	} {
		t.Run(name, func(t *testing.T) {
			srv, _ := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
				stream := conv(snapshotFrame(t) + ": ping\n\n" + changeFrame(t))
				for i := 0; i < len(stream); i++ { // one byte per write
					write(w, stream[i:i+1])
				}
				hold(r)
			})
			log, _ := newLogger()
			rcv := newReceived()
			stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
			rcv.wait(t)
			_ = stop()
			if rcv.maps[0].Value.ID != "campus" {
				t.Errorf("maps = %+v", rcv.maps)
			}
		})
	}
}

func TestSubscriberReloadEvent(t *testing.T) {
	srv, _ := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t)+frame("reload", "3", compact(t, "snapshot.json")))
		hold(r)
	})
	log, _ := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	_ = stop()
	if len(rcv.reloads) != 1 || rcv.reloads[0].Revision != 0 {
		t.Errorf("reloads = %+v", rcv.reloads)
	}
	if len(rcv.maps) != 0 {
		t.Errorf("a reload or snapshot reached OnMapSet: %+v", rcv.maps)
	}
}

func TestSubscriberReconnectsAfterServerRestart(t *testing.T) {
	srv, n := sseServer(t, func(n int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t))
		if n == 1 {
			return // the stream ends: the server went away
		}
		write(w, changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 20 * time.Millisecond})
	rcv.wait(t)
	_ = stop()
	if n.Load() < 2 {
		t.Errorf("connections = %d, want >= 2", n.Load())
	}
	if got := lb.lines("INFO"); len(got) != 1 {
		t.Errorf("info lines = %v, want exactly one (first loss after a success)", got)
	}
}

func TestSubscriberIncompatibleProtocolWarnsOnce(t *testing.T) {
	wantProtocol := fmt.Sprintf("%d.0", ProtocolMajor+1)
	snap := strings.Replace(compact(t, "snapshot.json"), `"protocol":"`+Protocol+`"`, `"protocol":"`+wantProtocol+`"`, 1)
	srv, n := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, frame("snapshot", "0", snap)+changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 3 && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	_ = stop()
	if n.Load() < 3 {
		t.Fatalf("connections = %d, want retries", n.Load())
	}
	if got := lb.lines("WARN"); len(got) != 1 || !strings.Contains(got[0], wantProtocol) {
		t.Errorf("warn lines = %v, want exactly one naming %s", got, wantProtocol)
	}
	if len(rcv.maps) != 0 {
		t.Error("a change from an incompatible server was dispatched")
	}
}

func TestSubscriberStoppedStackIsQuiet(t *testing.T) {
	srv := httptest.NewServer(http.NotFoundHandler())
	url := srv.URL
	srv.Close() // connection refused from here on
	log, lb := newLogger()
	stop := start(t, &Subscriber{URL: url, Logger: log, BackoffMin: 10 * time.Millisecond})
	time.Sleep(time.Second)
	if err := stop(); err != nil {
		t.Errorf("Run = %v", err)
	}
	if got := lb.lines("INFO"); len(got) > 1 {
		t.Errorf("info lines = %d, want at most 1: %v", len(got), got)
	}
	if got := lb.lines("WARN"); len(got) != 0 {
		t.Errorf("warn lines = %v", got)
	}
}

func TestSubscriberBadStatusRetries(t *testing.T) {
	var n atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		n.Add(1)
		http.Error(w, "no", http.StatusServiceUnavailable)
	}))
	defer srv.Close()
	log, _ := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	time.Sleep(150 * time.Millisecond)
	_ = stop()
	if n.Load() < 3 {
		t.Errorf("requests = %d", n.Load())
	}
}

func TestSubscriberStaleStreamReconnects(t *testing.T) {
	srv, n := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t)) // then silence
		hold(r)
	})
	log, _ := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Logger: log, StaleTimeout: 80 * time.Millisecond, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 2 && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	_ = stop()
	if n.Load() < 2 {
		t.Errorf("connections = %d, want a reconnect after silence", n.Load())
	}
}

func TestSubscriberPingKeepsStreamAlive(t *testing.T) {
	srv, n := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t))
		for {
			select {
			case <-r.Context().Done():
				return
			case <-time.After(30 * time.Millisecond):
				write(w, ": ping\n\n")
			}
		}
	})
	log, _ := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Logger: log, StaleTimeout: 100 * time.Millisecond})
	time.Sleep(400 * time.Millisecond)
	_ = stop()
	if n.Load() != 1 {
		t.Errorf("connections = %d, want 1", n.Load())
	}
}

func TestSubscriberOversizedEventReconnects(t *testing.T) {
	srv, n := sseServer(t, func(n int, w http.ResponseWriter, r *http.Request) {
		if n == 1 {
			write(w, "event: change\ndata: ")
			chunk := strings.Repeat("a", 64<<10)
			for i := 0; i < 20; i++ { // 1.25 MiB without a newline
				if _, err := w.Write([]byte(chunk)); err != nil {
					return
				}
			}
			return
		}
		write(w, snapshotFrame(t)+changeFrame(t))
		hold(r)
	})
	log, _ := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	rcv.wait(t)
	_ = stop()
	if n.Load() < 2 {
		t.Errorf("connections = %d", n.Load())
	}
}

func TestSubscriberBadChangeIsSkipped(t *testing.T) {
	srv, _ := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, snapshotFrame(t)+
			frame("change", "1", `{"kind":"nope.set","payload":{},"revision":1,"source":"x"}`)+
			frame("change", "2", `not json`)+
			changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	_ = stop()
	if got := lb.lines("WARN"); len(got) != 2 {
		t.Errorf("warn lines = %v, want 2", got)
	}
}

func TestSubscriberCancelWhileConnecting(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { hold(r) }))
	defer srv.Close()
	log, _ := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Logger: log})
	time.Sleep(50 * time.Millisecond)
	if err := stop(); err != nil {
		t.Errorf("Run = %v", err)
	}
}

func TestSSEParser(t *testing.T) {
	cases := []struct {
		name   string
		chunks []string
		want   []sseMessage
	}{
		{"lf", []string{"event: a\nid: 1\ndata: x\n\n"}, []sseMessage{{"a", "1", "x"}}},
		{"crlf", []string{"event: a\r\ndata: x\r\n\r\n"}, []sseMessage{{"a", "", "x"}}},
		{"cr", []string{"event: a\rdata: x\r\r"}, []sseMessage{{"a", "", "x"}}},
		{"crlf split between cr and lf", []string{"data: x\r", "\n\r", "\n"}, []sseMessage{{"", "", "x"}}},
		{"multi data", []string{"data: a\ndata: b\n\n"}, []sseMessage{{"", "", "a\nb"}}},
		{"comment ignored", []string{": ping\n\ndata: x\n\n"}, []sseMessage{{"", "", "x"}}},
		{"no space after colon", []string{"data:x\n\n"}, []sseMessage{{"", "", "x"}}},
		{"two events", []string{"data: 1\n\ndata: 2\n\n"}, []sseMessage{{"", "", "1"}, {"", "", "2"}}},
		{"byte at a time", strings.Split("event: c\nid: 9\ndata: d\n\n", ""), []sseMessage{{"c", "9", "d"}}},
		{"incomplete", []string{"data: x\n"}, nil},
		{"event name resets", []string{"event: a\ndata: 1\n\ndata: 2\n\n"}, []sseMessage{{"a", "", "1"}, {"", "", "2"}}},
	}
	for _, tc := range cases {
		t.Run(tc.name, func(t *testing.T) {
			p := newSSEParser(1 << 20)
			var got []sseMessage
			for _, c := range tc.chunks {
				msgs, err := p.feed([]byte(c))
				if err != nil {
					t.Fatal(err)
				}
				got = append(got, msgs...)
			}
			if fmt.Sprint(got) != fmt.Sprint(tc.want) {
				t.Errorf("got %q, want %q", got, tc.want)
			}
		})
	}
}

func TestSSEParserCaps(t *testing.T) {
	p := newSSEParser(16)
	if _, err := p.feed([]byte("data: " + strings.Repeat("a", 32))); err == nil {
		t.Error("an over-long line was accepted")
	}
	p = newSSEParser(16)
	var err error
	for i := 0; i < 5 && err == nil; i++ {
		_, err = p.feed([]byte("data: 0123456789\n"))
	}
	if err == nil {
		t.Error("over-long event data was accepted")
	}
}

func withEpoch(t *testing.T, epoch string) string {
	t.Helper()
	golden := compact(t, "snapshot.json")
	out := strings.Replace(golden, `"epoch":"golden-epoch"`, `"epoch":"`+epoch+`"`, 1)
	if out == golden && epoch != "golden-epoch" {
		t.Fatal("golden snapshot has no epoch to replace")
	}
	return out
}

func epochServer(t *testing.T, epochs ...string) (*httptest.Server, *atomic.Int32) {
	return sseServer(t, func(n int, w http.ResponseWriter, r *http.Request) {
		write(w, frame("snapshot", "0", withEpoch(t, epochs[min(n, len(epochs))-1])))
		if n < len(epochs) {
			return // the stream ends; the subscriber reconnects
		}
		hold(r)
	})
}

func TestSubscriberNewEpochIsAReload(t *testing.T) {
	srv, n := epochServer(t, "epoch-a", "epoch-b")
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	rcv.wait(t)
	time.Sleep(100 * time.Millisecond)
	_ = stop()
	if n.Load() < 2 {
		t.Fatalf("connections = %d", n.Load())
	}
	rcv.mu.Lock()
	defer rcv.mu.Unlock()
	if len(rcv.reloads) != 1 || rcv.reloads[0] != (Meta{Revision: 0}) {
		t.Errorf("reloads = %+v, want exactly one", rcv.reloads)
	}
	if !hasLine(lb.lines("INFO"), "epoch") {
		t.Errorf("no Info line for the new epoch: %v", lb.lines("INFO"))
	}
}

func TestSubscriberSameEpochIsNotAReload(t *testing.T) {
	srv, n := epochServer(t, "epoch-a", "epoch-a", "epoch-a")
	log, _ := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 3 && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	time.Sleep(50 * time.Millisecond)
	_ = stop()
	rcv.mu.Lock()
	defer rcv.mu.Unlock()
	if len(rcv.reloads) != 0 {
		t.Errorf("reloads = %+v, want none", rcv.reloads)
	}
}

func TestParseProtocolMatchesTheCppCheck(t *testing.T) {
	valid := map[string][2]int{"1.0": {1, 0}, "0.0": {0, 0}, "12.345": {12, 345}, "1.000000009": {1, 9}}
	for text, want := range valid {
		major, minor, ok := ParseProtocol(text)
		if !ok || major != want[0] || minor != want[1] {
			t.Errorf("ParseProtocol(%q) = %d, %d, %v; want %v", text, major, minor, ok, want)
		}
		if got, ok := ProtocolMajorOf(text); !ok || got != want[0] {
			t.Errorf("ProtocolMajorOf(%q) = %d, %v", text, got, ok)
		}
	}
	for _, text := range []string{"", "1", "1.", ".1", "+1.0", "-0.x", "-1.0", "1.-0", "1.+0", "1.x", "a.1", "1.0.0",
		" 1.0", "1.0 ", "1_0.0", "1234567890.0", "1.1234567890"} {
		if major, minor, ok := ParseProtocol(text); ok {
			t.Errorf("ParseProtocol(%q) = %d, %d, true; want malformed", text, major, minor)
		}
		if _, ok := ProtocolMajorOf(text); ok {
			t.Errorf("ProtocolMajorOf(%q) accepted a malformed protocol", text)
		}
	}
}

func TestSubscriberMalformedProtocolIsIncompatible(t *testing.T) {
	snap := strings.Replace(compact(t, "snapshot.json"), `"protocol":"`+Protocol+`"`, `"protocol":"+1.0"`, 1)
	srv, n := sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, frame("snapshot", "0", snap)+changeFrame(t))
		hold(r)
	})
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 2 && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	_ = stop()
	if got := lb.lines("WARN"); len(got) != 1 || !strings.Contains(got[0], "+1.0") {
		t.Errorf("warn lines = %v, want exactly one naming +1.0", got)
	}
	if len(rcv.maps) != 0 {
		t.Error("a change from a server with a malformed protocol was dispatched")
	}
}

// compatServer sends the given frames after a snapshot made from body, then holds the stream open.
func compatServer(t *testing.T, snapshot string, frames ...string) (*httptest.Server, *atomic.Int32) {
	return sseServer(t, func(_ int, w http.ResponseWriter, r *http.Request) {
		write(w, frame("snapshot", "0", snapshot)+strings.Join(frames, ""))
		hold(r)
	})
}

func TestSubscriberSkipsAnUnknownKindWithOneWarning(t *testing.T) {
	future := frame("change", "1", `{"kind":"future.set","payload":{"x":1},"revision":1,"source":"x"}`)
	srv, n := compatServer(t, compact(t, "snapshot.json"), future, future, changeFrame(t))
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	time.Sleep(50 * time.Millisecond)
	_ = stop()
	if n.Load() != 1 {
		t.Errorf("connections = %d, want 1 (no reconnect)", n.Load())
	}
	got := lb.lines("WARN")
	if len(got) != 1 || !strings.Contains(got[0], "future.set") {
		t.Errorf("warn lines = %v, want exactly one naming future.set", got)
	}
	if len(rcv.maps) != 1 {
		t.Errorf("maps = %+v, want the one after the unknown kind", rcv.maps)
	}
}

func TestSubscriberWarnsOncePerUnknownEventName(t *testing.T) {
	srv, n := compatServer(t, compact(t, "snapshot.json"),
		frame("mystery", "1", `{}`), frame("mystery", "2", `{}`), frame("other", "3", `{}`), changeFrame(t))
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	_ = stop()
	if n.Load() != 1 {
		t.Errorf("connections = %d, want 1", n.Load())
	}
	got := lb.lines("WARN")
	if len(got) != 2 || !strings.Contains(got[0], "mystery") || !strings.Contains(got[1], "other") {
		t.Errorf("warn lines = %v, want one for mystery and one for other", got)
	}
}

func TestSubscriberRejectsASnapshotWithoutEpochOrRevision(t *testing.T) {
	good := compact(t, "snapshot.json")
	var snap map[string]any
	if err := json.Unmarshal([]byte(good), &snap); err != nil {
		t.Fatal(err)
	}
	variant := func(mutate func(map[string]any)) string {
		m := map[string]any{}
		for k, v := range snap {
			m[k] = v
		}
		mutate(m)
		data, err := json.Marshal(m)
		if err != nil {
			t.Fatal(err)
		}
		return string(data)
	}
	cases := map[string]string{
		"missing epoch":    variant(func(m map[string]any) { delete(m, "epoch") }),
		"empty epoch":      variant(func(m map[string]any) { m["epoch"] = "" }),
		"missing revision": variant(func(m map[string]any) { delete(m, "revision") }),
	}
	for name, bad := range cases {
		for _, event := range []string{"snapshot", "reload"} {
			t.Run(name+" "+event, func(t *testing.T) {
				srv, n := sseServer(t, func(c int, w http.ResponseWriter, r *http.Request) {
					if c == 1 {
						write(w, frame(event, "0", bad)+changeFrame(t))
						hold(r)
						return
					}
					write(w, snapshotFrame(t))
					hold(r)
				})
				log, _ := newLogger()
				rcv := newReceived()
				stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
				deadline := time.Now().Add(5 * time.Second)
				for n.Load() < 2 && time.Now().Before(deadline) {
					time.Sleep(5 * time.Millisecond)
				}
				_ = stop()
				if n.Load() < 2 {
					t.Errorf("connections = %d, want a reconnect", n.Load())
				}
				if len(rcv.maps) != 0 {
					t.Errorf("a change after a malformed %s was dispatched: %+v", event, rcv.maps)
				}
			})
		}
	}
}

func TestSubscriberDecodesLeniently(t *testing.T) {
	var snap map[string]any
	if err := json.Unmarshal([]byte(compact(t, "snapshot.json")), &snap); err != nil {
		t.Fatal(err)
	}
	snap["futureKey"] = 1
	settings := snap["settings"].(map[string]any)
	settings["future"] = map[string]any{"a": 1}
	settings["weather"].(map[string]any)["futureField"] = 3
	delete(settings["map"].(map[string]any), "id") // a field an older server lacks
	data, err := json.Marshal(snap)
	if err != nil {
		t.Fatal(err)
	}
	change := frame("change", "9", `{"kind":"map.set","payload":{"id":"campus","futureField":1},"revision":9,"source":"x","futureEnvelope":1}`)
	srv, n := compatServer(t, string(data), change)
	log, lb := newLogger()
	rcv := newReceived()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: rcv.handlers(), Logger: log})
	rcv.wait(t)
	_ = stop()
	if n.Load() != 1 || len(rcv.maps) != 1 || rcv.maps[0].Value.ID != "campus" {
		t.Errorf("connections = %d, maps = %+v; want 1 and the campus change", n.Load(), rcv.maps)
	}
	if got := lb.lines("WARN"); len(got) != 0 {
		t.Errorf("warn lines = %v, want none", got)
	}
}

func TestSubscriberSameMajorOtherMinorWarnsOnce(t *testing.T) {
	protocol := fmt.Sprintf("%d.%d", ProtocolMajor, ProtocolMinor+1)
	snap := strings.Replace(compact(t, "snapshot.json"), `"protocol":"`+Protocol+`"`, `"protocol":"`+protocol+`"`, 1)
	srv, n := compatServer(t, snap)
	log, lb := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: Handlers{}, Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	time.Sleep(50 * time.Millisecond)
	_ = stop()
	if got := lb.lines("WARN"); len(got) != 1 || !strings.Contains(got[0], protocol) {
		t.Errorf("warn lines = %v, want exactly one naming %s", got, protocol)
	}
	if n.Load() != 1 {
		t.Errorf("connections = %d, want 1", n.Load())
	}
}

func TestSubscriberSameMajorOtherSchemaHashWarnsOnceAcrossReconnects(t *testing.T) {
	snap := strings.Replace(compact(t, "snapshot.json"), `"schemaHash":"`+SchemaHash+`"`, `"schemaHash":"other"`, 1)
	srv, n := sseServer(t, func(i int, w http.ResponseWriter, r *http.Request) {
		write(w, frame("snapshot", "0", snap))
		if i < 3 {
			return // the stream ends; the subscriber reconnects
		}
		hold(r)
	})
	log, lb := newLogger()
	stop := start(t, &Subscriber{URL: srv.URL, Handlers: Handlers{}, Logger: log, BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond})
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 3 && time.Now().Before(deadline) {
		time.Sleep(5 * time.Millisecond)
	}
	_ = stop()
	if got := lb.lines("WARN"); len(got) != 1 {
		t.Errorf("warn lines = %v, want exactly one", got)
	}
}

// settingsLog records OnSettings calls.
type settingsLog struct {
	mu    sync.Mutex
	calls []settingsCall
}

type settingsCall struct {
	settings Settings
	meta     Meta
}

func (l *settingsLog) record(s Settings, m Meta) {
	l.mu.Lock()
	defer l.mu.Unlock()
	l.calls = append(l.calls, settingsCall{s, m})
}

func (l *settingsLog) snapshot() []settingsCall {
	l.mu.Lock()
	defer l.mu.Unlock()
	return append([]settingsCall(nil), l.calls...)
}

func (l *settingsLog) waitFor(t *testing.T, n int) {
	t.Helper()
	deadline := time.Now().Add(5 * time.Second)
	for len(l.snapshot()) < n && time.Now().Before(deadline) {
		time.Sleep(2 * time.Millisecond)
	}
	if got := len(l.snapshot()); got < n {
		t.Fatalf("OnSettings calls = %d, want at least %d", got, n)
	}
}

func withRevision(t *testing.T, epoch string, revision int) string {
	t.Helper()
	out := strings.Replace(withEpoch(t, epoch), `"revision":0`, fmt.Sprintf(`"revision":%d`, revision), 1)
	if revision != 0 && out == withEpoch(t, epoch) {
		t.Fatal("golden snapshot has no revision to replace")
	}
	return out
}

func fastSubscriber(url string, log *slog.Logger, rcv *received, sl *settingsLog) *Subscriber {
	return &Subscriber{URL: url, Handlers: rcv.handlers(), Logger: log, OnSettings: sl.record,
		BackoffMin: 5 * time.Millisecond, BackoffMax: 10 * time.Millisecond}
}

func TestSubscriberOnSettingsFirstSnapshot(t *testing.T) {
	srv, _ := compatServer(t, compact(t, "snapshot.json"))
	log, _ := newLogger()
	sl := &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, newReceived(), sl))
	sl.waitFor(t, 1)
	time.Sleep(30 * time.Millisecond)
	_ = stop()
	calls := sl.snapshot()
	if len(calls) != 1 || calls[0].settings != DefaultSettings() || calls[0].meta != (Meta{Revision: 0}) {
		t.Errorf("calls = %+v, want one with the default settings at revision 0", calls)
	}
}

func TestSubscriberOnSettingsOnReload(t *testing.T) {
	srv, _ := compatServer(t, compact(t, "snapshot.json"), frame("reload", "5", withRevision(t, "golden-epoch", 5)))
	log, _ := newLogger()
	rcv, sl := newReceived(), &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, rcv, sl))
	sl.waitFor(t, 2)
	_ = stop()
	calls := sl.snapshot()
	if len(calls) != 2 || calls[1].meta != (Meta{Revision: 5}) {
		t.Errorf("calls = %+v, want the snapshot and then the reload at revision 5", calls)
	}
	if len(rcv.reloads) != 1 {
		t.Errorf("reload handler calls = %d, want 1", len(rcv.reloads))
	}
}

func TestSubscriberOnSettingsOnNewEpoch(t *testing.T) {
	srv, _ := epochServer(t, "epoch-a", "epoch-b")
	log, _ := newLogger()
	rcv, sl := newReceived(), &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, rcv, sl))
	sl.waitFor(t, 2)
	_ = stop()
	rcv.mu.Lock()
	defer rcv.mu.Unlock()
	if len(rcv.reloads) != 1 {
		t.Errorf("reload handler calls = %d, want 1 alongside OnSettings", len(rcv.reloads))
	}
}

func TestSubscriberOnSettingsOnSameEpochRevisionChange(t *testing.T) {
	// Connection 1: snapshot 0 and the change at revision 8. Connection 2: snapshot at 8, nothing missed.
	// Connection 3: snapshot at 9, so one change was missed. Connection 4: snapshot at 9 again.
	srv, n := sseServer(t, func(i int, w http.ResponseWriter, r *http.Request) {
		switch i {
		case 1:
			write(w, frame("snapshot", "0", withRevision(t, "epoch-a", 0))+changeFrame(t))
		case 2:
			write(w, frame("snapshot", "8", withRevision(t, "epoch-a", 8)))
		case 3:
			write(w, frame("snapshot", "9", withRevision(t, "epoch-a", 9)))
		default:
			write(w, frame("snapshot", "9", withRevision(t, "epoch-a", 9)))
			hold(r)
		}
		// Connections 1 to 3 end here and the subscriber reconnects; connection 4 holds.
	})
	log, _ := newLogger()
	rcv, sl := newReceived(), &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, rcv, sl))
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 4 && time.Now().Before(deadline) {
		time.Sleep(2 * time.Millisecond)
	}
	time.Sleep(50 * time.Millisecond)
	_ = stop()
	var revisions []uint64
	for _, c := range sl.snapshot() {
		revisions = append(revisions, c.meta.Revision)
	}
	if fmt.Sprint(revisions) != "[0 9]" {
		t.Errorf("OnSettings revisions = %v, want [0 9]: the first snapshot and the one that missed a change", revisions)
	}
	rcv.mu.Lock()
	defer rcv.mu.Unlock()
	if len(rcv.reloads) != 0 {
		t.Errorf("reloads = %+v, want none", rcv.reloads)
	}
}

func TestSubscriberOnSettingsUnchangedReconnectIsQuiet(t *testing.T) {
	srv, n := epochServer(t, "epoch-a", "epoch-a", "epoch-a")
	log, _ := newLogger()
	sl := &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, newReceived(), sl))
	deadline := time.Now().Add(5 * time.Second)
	for n.Load() < 3 && time.Now().Before(deadline) {
		time.Sleep(2 * time.Millisecond)
	}
	time.Sleep(50 * time.Millisecond)
	_ = stop()
	if calls := sl.snapshot(); len(calls) != 1 {
		t.Errorf("OnSettings calls = %d, want 1 (the first snapshot only)", len(calls))
	}
}

func TestSubscriberDefaultClientIgnoresProxyEnvironment(t *testing.T) {
	proxy := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { t.Error("the subscriber went through the proxy") }))
	defer proxy.Close()
	t.Setenv("HTTP_PROXY", proxy.URL)
	t.Setenv("http_proxy", proxy.URL)
	srv, _ := compatServer(t, compact(t, "snapshot.json"))
	log, _ := newLogger()
	sl := &settingsLog{}
	stop := start(t, fastSubscriber(srv.URL, log, newReceived(), sl))
	sl.waitFor(t, 1)
	_ = stop()

	// The proxy environment is read once per process, so also check the default client directly.
	tr, ok := directClient().Transport.(*http.Transport)
	if !ok || tr.Proxy != nil {
		t.Fatalf("default client transport = %#v, want an http.Transport without a proxy", directClient().Transport)
	}
	if directClient().Timeout != 0 {
		t.Error("the stream client must have no overall timeout")
	}
}
