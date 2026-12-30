package probe

import (
	"context"
	"time"

	"ThroneCore/internal/speedrank"
)

// Measure one real member, not the "proxy" outbound used by a manual current-connection test.
func MeasureMember(ctx context.Context, box Box, tag string) (speedrank.Measurement, *SpeedTestResult) {
	ctx, cancel := context.WithTimeout(LiveInstance(ctx), 5*time.Second)
	defer cancel()
	var rate int64
	result := runBatch(ctx, box, []string{tag}, 1, batchProbe[SpeedTestResult]{
		timeout: 4 * time.Second,
		run: func(ctx context.Context, tag string, via *route) *SpeedTestResult {
			client, closeClient := via.httpClient()
			defer closeClient()
			n, bps, err := speedrank.Download(ctx, client)
			rate = bps
			return &SpeedTestResult{Tag: tag, DlBytes: n, Error: err}
		},
		fail: func(tag string, err error, _ time.Time) *SpeedTestResult {
			return &SpeedTestResult{Tag: tag, Error: err}
		},
		failure: func(result *SpeedTestResult) *error { return &result.Error },
		publish: func(*SpeedTestResult) {},
	})[0]
	if result.Error != nil || ctx.Err() != nil {
		rate = 0
	}
	return speedrank.Measurement{Tag: tag, BytesPerSecond: rate, At: time.Now()}, result
}
