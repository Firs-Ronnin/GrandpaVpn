package speedrank

import (
	"context"
	"errors"
	"io"
	"net/http"
	"time"
)

const (
	sampleBytes = 1 << 20
	sampleURL   = "https://speed.cloudflare.com/__down?bytes=1048576"
)

// Only the synthetic request is bounded. The client dials through the requested live outbound.
func Download(ctx context.Context, client *http.Client) (bytes, bytesPerSecond int64, err error) {
	ctx, cancel := context.WithTimeout(ctx, 4*time.Second)
	defer cancel()
	req, err := http.NewRequestWithContext(ctx, http.MethodGet, sampleURL, nil)
	if err != nil {
		return 0, 0, err
	}
	req.Header.Set("Accept-Encoding", "identity")
	req.Header.Set("Cache-Control", "no-cache")
	client.CheckRedirect = func(*http.Request, []*http.Request) error { return http.ErrUseLastResponse }
	resp, err := client.Do(req)
	if err != nil {
		return 0, 0, err
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK || resp.ContentLength != -1 && resp.ContentLength != sampleBytes ||
		resp.Header.Get("Content-Encoding") != "" && resp.Header.Get("Content-Encoding") != "identity" {
		return 0, 0, errors.New("unexpected speed sample response")
	}
	start := time.Now()
	n, err := io.Copy(io.Discard, io.LimitReader(resp.Body, sampleBytes+1))
	elapsed := time.Since(start)
	if err != nil {
		return n, 0, err
	}
	if n != sampleBytes || elapsed <= 0 || ctx.Err() != nil {
		return n, 0, errors.New("invalid speed sample")
	}
	return n, n * int64(time.Second) / elapsed.Nanoseconds(), nil
}
