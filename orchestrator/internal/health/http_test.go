package health

import (
	"context"
	"net/http"
	"net/http/httptest"
	"sync"
	"testing"
	"time"
)

func httpClassify(status int, body []byte) (Observation, bool) {
	if status != http.StatusOK {
		return Observation{Healthy: false, Facts: []Fact{{Key: "s", Label: "State", Value: "bad"}}}, true
	}
	return Observation{Healthy: string(body) == "ok", Facts: []Fact{{Key: "s", Label: "State", Value: string(body)}}}, true
}

type collector struct {
	mu  sync.Mutex
	obs []Observation
	ch  chan struct{}
}

func newCollector() *collector { return &collector{ch: make(chan struct{}, 100)} }

func (c *collector) report(o Observation) {
	c.mu.Lock()
	c.obs = append(c.obs, o)
	c.mu.Unlock()
	c.ch <- struct{}{}
}

func (c *collector) wait(t *testing.T) Observation {
	t.Helper()
	select {
	case <-c.ch:
	case <-time.After(3 * time.Second):
		t.Fatal("no observation")
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.obs[len(c.obs)-1]
}

func runHTTP(t *testing.T, p *HTTPGet, c *collector) (cancel func(), done chan error) {
	t.Helper()
	ctx, cancelCtx := context.WithCancel(context.Background())
	done = make(chan error, 1)
	go func() { done <- p.Run(ctx, c.report) }()
	return cancelCtx, done
}

func TestHTTPGetHealthy(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte("ok")) }))
	defer srv.Close()
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: srv.URL, Interval: 10 * time.Millisecond, Classify: httpClassify}, c)
	o := c.wait(t)
	if !o.Healthy || len(o.Facts) != 1 || o.Facts[0].Value != "ok" {
		t.Errorf("obs = %+v", o)
	}
	cancel()
	if err := <-done; err != nil {
		t.Errorf("Run = %v, want nil", err)
	}
}

func TestHTTPGetUnhealthyStatus(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { w.WriteHeader(500) }))
	defer srv.Close()
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: srv.URL, Interval: 10 * time.Millisecond, Classify: httpClassify}, c)
	defer func() { cancel(); <-done }()
	if o := c.wait(t); o.Healthy {
		t.Errorf("obs = %+v, want unhealthy", o)
	}
}

func TestHTTPGetTransportErrorReportsNothing(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {}))
	url := srv.URL
	srv.Close()
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: url, Interval: 10 * time.Millisecond, Timeout: 100 * time.Millisecond, Classify: httpClassify}, c)
	time.Sleep(200 * time.Millisecond)
	cancel()
	if err := <-done; err != nil {
		t.Errorf("Run = %v, want nil", err)
	}
	if len(c.obs) != 0 {
		t.Errorf("reported %d observations for a closed server", len(c.obs))
	}
}

func TestHTTPGetUnclassifiableReportsNothing(t *testing.T) {
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte("x")) }))
	defer srv.Close()
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: srv.URL, Interval: 10 * time.Millisecond,
		Classify: func(int, []byte) (Observation, bool) { return Observation{}, false }}, c)
	time.Sleep(100 * time.Millisecond)
	cancel()
	<-done
	if len(c.obs) != 0 {
		t.Errorf("reported %d observations", len(c.obs))
	}
}

func TestHTTPGetNeedsURLAndClassify(t *testing.T) {
	if err := (&HTTPGet{}).Run(context.Background(), func(Observation) {}); err == nil {
		t.Error("want an error")
	}
}

func TestHTTPGetHangingServerTimesOut(t *testing.T) {
	release := make(chan struct{})
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { <-release }))
	defer srv.Close()
	defer close(release)
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: srv.URL, Interval: 10 * time.Millisecond, Timeout: 50 * time.Millisecond, Classify: httpClassify}, c)
	time.Sleep(200 * time.Millisecond)
	cancel()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("Run did not return")
	}
}

func TestHTTPGetIgnoresProxyEnvironment(t *testing.T) {
	proxy := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { t.Error("the probe went through the proxy") }))
	defer proxy.Close()
	t.Setenv("HTTP_PROXY", proxy.URL)
	t.Setenv("http_proxy", proxy.URL)
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) { _, _ = w.Write([]byte("ok")) }))
	defer srv.Close()
	c := newCollector()
	cancel, done := runHTTP(t, &HTTPGet{URL: srv.URL, Interval: 10 * time.Millisecond, Classify: httpClassify}, c)
	if o := c.wait(t); !o.Healthy {
		t.Errorf("observation = %+v, want healthy", o)
	}
	cancel()
	<-done

	// The proxy environment is read once per process, so also check the default client directly: a remote host
	// must not be routed through a proxy either.
	tr, ok := directClient().Transport.(*http.Transport)
	if !ok || tr.Proxy != nil {
		t.Fatalf("default client transport = %#v, want an http.Transport without a proxy", directClient().Transport)
	}
}
