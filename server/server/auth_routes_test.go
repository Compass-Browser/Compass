package server_test

// Every route needs a sync token unless it's listed here as public, so a
// new one can't be left open by mistake.

import (
	"context"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"github.com/go-chi/chi/v5"
	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/brave/go-sync/datastore/datastoretest"
	"github.com/brave/go-sync/server"
)

// publicRoutes answer without a token, and why that's right.
var publicRoutes = map[string]string{
	"GET /health-check":                   "says only that it runs",
	"GET /healthz":                        "says only that it runs",
	"GET /v2/compass/info":                "whether the server has a sign-in",
	"POST /v2/compass/login":              "checks the token itself once sign-in is on",
	"GET /v2/compass/login/callback":      "the identity provider's redirect",
	"GET /v2/compass/login/{id}":          "the login's unguessable ID",
	"GET /v2/compass/login/{id}/start":    "the login's unguessable ID",
	"POST /v2/compass/login/{id}/approve": "the login's unguessable ID and the page's cookie",
	"POST /v2/compass/login/{id}/deny":    "the login's unguessable ID and the page's cookie",
	"DELETE /v2/compass/pair/{slot}":      "the pairing slot's unguessable ID",
	"POST /v2/compass/pair/{slot}/join":   "the pairing slot's unguessable ID",
	"POST /v2/compass/pair/{slot}/msg":    "the pairing slot's unguessable ID",
	"GET /v2/compass/pair/{slot}/msg":     "the pairing slot's unguessable ID",
}

func TestEveryRouteNeedsAToken(t *testing.T) {
	cfg, err := server.LoadConfig()
	require.NoError(t, err)
	db, err := datastoretest.NewSQLite(t.TempDir())
	require.NoError(t, err)
	t.Cleanup(func() { db.Close() })
	ctx, logger := server.SetupLogger(context.Background())
	ctx, router, hub, err := server.SetupRouter(ctx, logger, cfg, db)
	require.NoError(t, err)
	t.Cleanup(hub.Close)

	path := strings.NewReplacer("{room}", unknownRoom, "{client}", strings.Repeat("ab", 32),
		"{invite}", "invite", "{cache_guid}", "guid", "/*/", "/")
	seen := map[string]bool{}
	checked := 0
	err = chi.Walk(router, func(method, route string, _ http.Handler, _ ...func(http.Handler) http.Handler) error {
		name := method + " " + route
		if _, public := publicRoutes[name]; public {
			seen[name] = true
			return nil
		}
		for _, token := range []string{"", "Bearer ", "Bearer bm90IGEgdG9rZW4="} {
			req := httptest.NewRequestWithContext(ctx, method, path.Replace(route), strings.NewReader("{}"))
			if token != "" {
				req.Header.Set("Authorization", token)
			}
			rec := httptest.NewRecorder()
			router.ServeHTTP(rec, req)
			if rec.Code == http.StatusMethodNotAllowed {
				// A handler for every method that takes only some.
				continue
			}
			checked++
			assert.Equal(t, http.StatusUnauthorized, rec.Code, "%s with %q", name, token)
		}
		return nil
	})
	require.NoError(t, err)
	assert.Greater(t, checked, 60, "the routes were walked")
	for name := range publicRoutes {
		assert.True(t, seen[name], "%s is gone: take it off the list", name)
	}
}
