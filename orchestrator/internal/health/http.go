package health

import (
	"context"
	"errors"
	"io"
	"net/http"
	"time"
)

// Defaults for HTTPGet.
const (
	// DefaultHTTPInterval polls once per second.
	DefaultHTTPInterval = time.Second
	// DefaultHTTPTimeout bounds one request.
	DefaultHTTPTimeout = 2 * time.Second
	// maxHTTPBody caps how much of a response is read.
	maxHTTPBody = 64 << 10
)

// HTTPGet probes an HTTP endpoint by requesting it once per Interval and
// classifying each response. A request that fails at the transport level
// (connection refused, timeout) reports nothing, so a dead endpoint shows up
// as silence, which the monitor turns into its liveness timeout.
type HTTPGet struct {
	// URL is the endpoint, for example "http://127.0.0.1:8767/v1/health".
	URL string
	// Interval is the poll period; zero means DefaultHTTPInterval.
	Interval time.Duration
	// Timeout bounds one request; zero means DefaultHTTPTimeout.
	Timeout time.Duration
	// Classify decodes one response. It returns ok=false for a response it
	// cannot make sense of, which is dropped without any report.
	Classify func(status int, body []byte) (obs Observation, ok bool)
	// Client is the HTTP client; nil means a client that ignores HTTP_PROXY.
	Client *http.Client
}

// Run implements Probe.
func (p *HTTPGet) Run(ctx context.Context, report func(Observation)) error {
	if p.URL == "" || p.Classify == nil {
		return errors.New("health: HTTPGet needs URL and Classify")
	}
	interval := p.Interval
	if interval <= 0 {
		interval = DefaultHTTPInterval
	}
	timeout := p.Timeout
	if timeout <= 0 {
		timeout = DefaultHTTPTimeout
	}
	client := p.Client
	if client == nil {
		client = directClient()
	}
	t := time.NewTicker(interval)
	defer t.Stop()
	for {
		if obs, ok := p.poll(ctx, client, timeout); ok {
			report(obs)
		}
		select {
		case <-ctx.Done():
			return nil
		case <-t.C:
		}
	}
}

// poll makes one request. It reports ok=false when there is nothing to report.
func (p *HTTPGet) poll(ctx context.Context, client *http.Client, timeout time.Duration) (Observation, bool) {
	ctx, cancel := context.WithTimeout(ctx, timeout)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, p.URL, nil)
	if err != nil {
		return Observation{}, false
	}
	resp, err := client.Do(req)
	if err != nil {
		return Observation{}, false
	}
	defer resp.Body.Close()
	body, err := io.ReadAll(io.LimitReader(resp.Body, maxHTTPBody))
	if err != nil {
		return Observation{}, false
	}
	return p.Classify(resp.StatusCode, body)
}

// directClient returns a client that never uses a proxy: the probe talks to a local container, and a proxy set in
// the environment must not capture it.
func directClient() *http.Client {
	transport := http.DefaultTransport.(*http.Transport).Clone()
	transport.Proxy = nil
	return &http.Client{Transport: transport}
}
