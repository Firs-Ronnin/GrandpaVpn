package speedrank

import (
	"bytes"
	"context"
	"io"
	"net/http"
	"testing"
	"time"
)

type testTransport func(*http.Request) (*http.Response, error)

func (f testTransport) RoundTrip(r *http.Request) (*http.Response, error) { return f(r) }

// A pure memory copy can begin and end in the same Windows clock tick.
type sampleBody struct {
	io.Reader
	delayed bool
}

func (b *sampleBody) Read(buf []byte) (int, error) {
	if !b.delayed {
		b.delayed = true
		time.Sleep(5 * time.Millisecond)
	}
	return b.Reader.Read(buf)
}

func TestDownload(t *testing.T) {
	for _, tc := range []struct {
		name         string
		status, size int
		compressed   bool
		valid        bool
	}{
		{"valid", 200, sampleBytes, false, true},
		{"http failure", 503, sampleBytes, false, false},
		{"short", 200, 100, false, false},
		{"oversized", 200, sampleBytes * 2, false, false},
		{"compressed", 200, sampleBytes, true, false},
		{"redirect", 302, sampleBytes, false, false},
	} {
		t.Run(tc.name, func(t *testing.T) {
			client := &http.Client{Transport: testTransport(func(r *http.Request) (*http.Response, error) {
				if r.Method != "GET" || r.URL.String() != sampleURL || r.Header.Get("Accept-Encoding") != "identity" {
					t.Fatalf("bad request %v", r)
				}
				h := make(http.Header)
				if tc.compressed {
					h.Set("Content-Encoding", "gzip")
				}
				if tc.status == 302 {
					h.Set("Location", "https://invalid.invalid/")
				}
				body := &sampleBody{Reader: bytes.NewReader(make([]byte, tc.size))}
				return &http.Response{StatusCode: tc.status, Header: h, Body: io.NopCloser(body), ContentLength: -1}, nil
			})}
			n, rate, err := Download(context.Background(), client)
			if (err == nil) != tc.valid || (rate > 0) != tc.valid || n > sampleBytes+1 || tc.valid && n != sampleBytes {
				t.Fatalf("bytes=%d rate=%d err=%v", n, rate, err)
			}
		})
	}
}

func TestDownloadCancel(t *testing.T) {
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	client := &http.Client{Transport: testTransport(func(r *http.Request) (*http.Response, error) {
		if deadline, ok := r.Context().Deadline(); !ok || time.Until(deadline) > 4*time.Second {
			t.Fatal("missing deadline")
		}
		cancel()
		<-r.Context().Done()
		return nil, r.Context().Err()
	})}
	if _, rate, err := Download(ctx, client); err == nil || rate != 0 {
		t.Fatal("accepted aborted response")
	}
}
