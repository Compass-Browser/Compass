package rooms_test

// Who may use the room routes. Each route is in |routes| with a request a
// member could send; a route that isn't there fails the tests, so a new one
// is checked for strangers too.

import (
	"crypto/ed25519"
	"crypto/rand"
	"encoding/base64"
	"encoding/json"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"github.com/go-chi/chi/v5"
	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/brave/go-sync/auth/authtest"
	"github.com/brave/go-sync/datastore"
	"github.com/brave/go-sync/datastore/datastoretest"
	"github.com/brave/go-sync/rooms"
)

const (
	roomID = "AAAAAAAAAAAAAAAAAAAAAA"
	issuer = "https://id.example"
)

var (
	owner    = strings.Repeat("0a", 32)
	editor   = strings.Repeat("0b", 32)
	stranger = strings.Repeat("0c", 32)
	pub      = b64(make([]byte, rooms.IdentityKeyBytes))
	sealed   = b64(make([]byte, rooms.EnvelopeBytes))
	secret   = make([]byte, rooms.SecretBytes)
	// SHA-256 of |secret|.
	secretHash = "66687aadf862bd776c8fc18b8e9f8e20089714856ee233b3902a591d0d5f2925"
)

func b64(b []byte) string { return base64.StdEncoding.EncodeToString(b) }

type obj = map[string]any

// routes: a well-formed body for each route of a room.
var routes = map[string]any{
	"GET /compass/rooms/{room}/":                    nil,
	"DELETE /compass/rooms/{room}/":                 nil,
	"GET /compass/rooms/{room}/changes":             nil,
	"POST /compass/rooms/{room}/records":            obj{"records": []obj{{"id": "n", "epoch": 1, "ciphertext": b64(make([]byte, 40))}}},
	"POST /compass/rooms/{room}/invites":            obj{"role": "editor", "secret_hash": secretHash},
	"DELETE /compass/rooms/{room}/invites/{invite}": nil,
	"POST /compass/rooms/{room}/join":               obj{"identity_pub": pub},
	"POST /compass/rooms/{room}/members":            obj{"members": []obj{{"client_id": stranger, "role": "editor", "identity_pub": pub, "envelopes": []obj{{"epoch": 1, "sealed": sealed}}}}},
	"PATCH /compass/rooms/{room}/members/{client}":  obj{"role": "viewer"},
	"DELETE /compass/rooms/{room}/members/{client}": nil,
	"POST /compass/rooms/{room}/owner":              obj{"client_id": stranger},
	"POST /compass/rooms/{room}/successor":          obj{"identity_pub": pub, "envelopes": []obj{{"epoch": 1, "sealed": sealed}}},
	"POST /compass/rooms/{room}/epochs":             obj{"epoch": 2, "envelopes": []obj{{"client_id": stranger, "epoch": 2, "sealed": sealed}}},
	"POST /compass/rooms/{room}/envelopes":          obj{"envelopes": []obj{{"client_id": stranger, "epoch": 1, "sealed": sealed}}},
}

// notOfARoom: the routes that name no room, by what they give a stranger
// (their own data).
var notOfARoom = map[string]bool{
	"GET /compass/rooms": true, "POST /compass/rooms": true,
	"GET /compass/identity": true, "PUT /compass/identity": true,
	"GET /compass/directory": true,
}

// api is the handler on its own database. The token is the chain's ID, or
// "unlisted " and the ID for a chain the private server doesn't list.
type api struct {
	t      *testing.T
	router *chi.Mux
}

func newAPI(t *testing.T) *api {
	t.Helper()
	db, err := datastoretest.NewSQLite(t.TempDir())
	require.NoError(t, err)
	t.Cleanup(func() { db.Close() })
	// Signed in with the company, so it can be invited by email.
	_, err = db.SaveOIDCLogin(t.Context(), datastore.OIDCLogin{Issuer: issuer, Subject: "s",
		Email: "s@example.com"}, stranger, time.Time{}, time.Now())
	require.NoError(t, err)
	h := rooms.New(rooms.Config{
		Store: db,
		Authorize: func(r *http.Request) (string, bool, error) {
			token := r.Header.Get("Authorization")
			if token == "" {
				return "", false, errors.New("no token")
			}
			id, unlisted := strings.CutPrefix(token, "unlisted ")
			return id, !unlisted, nil
		},
		OIDCIssuer: issuer,
		MaxWait:    time.Millisecond,
	})
	r := chi.NewRouter()
	h.Register(r)
	return &api{t: t, router: r}
}

func (a *api) call(who, method, path string, body any) (int, string) {
	a.t.Helper()
	raw := ""
	if body != nil {
		b, err := json.Marshal(body)
		require.NoError(a.t, err)
		raw = string(b)
	}
	req := httptest.NewRequest(method, path, strings.NewReader(raw))
	if who != "" {
		req.Header.Set("Authorization", who)
	}
	if strings.HasSuffix(path, "/successor") {
		// Its second token, a valid one.
		_, key, err := ed25519.GenerateKey(rand.Reader)
		require.NoError(a.t, err)
		linked, _ := authtest.TokenFor(key, time.Now().UnixMilli())
		req.Header.Set(rooms.LinkedTokenHeader, linked)
	}
	rec := httptest.NewRecorder()
	a.router.ServeHTTP(rec, req)
	return rec.Code, rec.Body.String()
}

// walk calls |f| for every route.
func (a *api) walk(f func(method, route string)) {
	a.t.Helper()
	require.NoError(a.t, chi.Walk(a.router,
		func(method, route string, _ http.Handler, _ ...func(http.Handler) http.Handler) error {
			f(method, route)
			return nil
		}))
}

func pathOf(route, invite string) string {
	return strings.NewReplacer("{room}", roomID, "{invite}", invite, "{client}", editor).Replace(route)
}

// shared makes the room: |owner|'s, with |editor| in it and a record.
// Returns the invite's ID.
func (a *api) shared() string {
	a.t.Helper()
	code, out := a.call(owner, "POST", "/compass/rooms",
		obj{"id": roomID, "kind": "folder", "identity_pub": pub, "envelope": sealed})
	require.Equal(a.t, http.StatusCreated, code, out)
	code, out = a.call(owner, "POST", pathOf("/compass/rooms/{room}/invites", ""),
		obj{"role": "editor", "secret_hash": secretHash})
	require.Equal(a.t, http.StatusCreated, code, out)
	var inv struct {
		ID string `json:"id"`
	}
	require.NoError(a.t, json.Unmarshal([]byte(out), &inv))
	code, out = a.call(editor, "POST", pathOf("/compass/rooms/{room}/join", ""), obj{"identity_pub": pub,
		"invite_id": inv.ID, "secret": base64.RawURLEncoding.EncodeToString(secret)})
	require.Equal(a.t, http.StatusOK, code, out)
	code, out = a.call(editor, "POST", pathOf("/compass/rooms/{room}/records", ""),
		routes["POST /compass/rooms/{room}/records"])
	require.Equal(a.t, http.StatusOK, code, out)
	return inv.ID
}

// room is all the owner sees of it: the same as long as nothing changed.
func (a *api) room() string {
	a.t.Helper()
	code, view := a.call(owner, "GET", pathOf("/compass/rooms/{room}/", ""), nil)
	require.Equal(a.t, http.StatusOK, code, view)
	code, changes := a.call(owner, "GET", pathOf("/compass/rooms/{room}/changes", "")+"?since=0", nil)
	require.Equal(a.t, http.StatusOK, code, changes)
	return view + changes
}

func TestEveryRouteChecksTheToken(t *testing.T) {
	a := newAPI(t)
	invite := a.shared()
	before := a.room()
	n := 0
	a.walk(func(method, route string) {
		n++
		code, out := a.call("", method, pathOf(route, invite), routes[method+" "+route])
		assert.Equal(t, http.StatusUnauthorized, code, "%s %s: %s", method, route, out)
	})
	assert.Equal(t, len(routes)+len(notOfARoom), n)
	assert.Equal(t, before, a.room())
}

// A chain that isn't in the room, on a public server or not on a private
// one's list, reads and changes nothing, and isn't told what's in it.
func TestStrangersGetNothing(t *testing.T) {
	a := newAPI(t)
	invite := a.shared()
	before := a.room()
	for _, who := range []string{stranger, "unlisted " + stranger} {
		a.walk(func(method, route string) {
			name := method + " " + route
			if notOfARoom[name] {
				return
			}
			body, ok := routes[name]
			if !assert.True(t, ok, "%s is new: add it to |routes|", name) {
				return
			}
			code, out := a.call(who, method, pathOf(route, invite), body)
			assert.Contains(t, []int{http.StatusForbidden, http.StatusNotFound}, code, "%s by %s: %s", name, who, out)
			for _, member := range []string{owner, editor, invite, "ciphertext"} {
				assert.NotContains(t, out, member, "%s by %s", name, who)
			}
			// Nor does a real invite's ID without its secret help.
			if strings.HasSuffix(route, "/join") {
				code, out = a.call(who, method, pathOf(route, invite), obj{"identity_pub": pub, "invite_id": invite,
					"secret": base64.RawURLEncoding.EncodeToString([]byte(strings.Repeat("x", rooms.SecretBytes)))})
				assert.Equal(t, http.StatusForbidden, code, out)
			}
		})
	}
	assert.Equal(t, before, a.room(), "a stranger changed the room")
}

// A room that isn't there answers a stranger as one that is.
func TestRoomsArentShownToExist(t *testing.T) {
	a := newAPI(t)
	invite := a.shared()
	other := strings.Repeat("B", 21) + "A"
	a.walk(func(method, route string) {
		name := method + " " + route
		if notOfARoom[name] {
			return
		}
		path := pathOf(route, invite)
		code, out := a.call(stranger, method, path, routes[name])
		noCode, noOut := a.call(stranger, method, strings.Replace(path, roomID, other, 1), routes[name])
		assert.Equal(t, noCode, code, name)
		assert.Equal(t, noOut, out, name)
	})
}

// Someone removed from the room is a stranger again, whatever they had.
func TestRemovedMembersGetNothing(t *testing.T) {
	a := newAPI(t)
	invite := a.shared()
	code, out := a.call(owner, "DELETE", pathOf("/compass/rooms/{room}/members/{client}", ""), nil)
	require.Less(t, code, 300, out)
	before := a.room()
	a.walk(func(method, route string) {
		name := method + " " + route
		if notOfARoom[name] {
			return
		}
		code, out := a.call(editor, method, pathOf(route, invite), routes[name])
		assert.Contains(t, []int{http.StatusForbidden, http.StatusNotFound}, code, "%s: %s", name, out)
		assert.NotContains(t, out, "ciphertext", name)
		assert.NotContains(t, out, "sealed", name)
	})
	assert.Equal(t, before, a.room())
}

// A viewer reads; the server, not only the browser, refuses its writes.
func TestViewersDontWrite(t *testing.T) {
	a := newAPI(t)
	invite := a.shared()
	code, out := a.call(owner, "PATCH", pathOf("/compass/rooms/{room}/members/{client}", ""), obj{"role": "viewer"})
	require.Less(t, code, 300, out)
	before := a.room()
	a.walk(func(method, route string) {
		name := method + " " + route
		if notOfARoom[name] || method == "GET" || strings.HasSuffix(route, "/join") ||
			strings.HasSuffix(route, "/successor") || strings.HasSuffix(route, "/members/{client}") {
			return // Reading, and what a member may do with its own membership.
		}
		code, out := a.call(editor, method, pathOf(route, invite), routes[name])
		assert.Equal(t, http.StatusForbidden, code, "%s: %s", name, out)
	})
	// Not even its own role.
	code, out = a.call(editor, "PATCH", pathOf("/compass/rooms/{room}/members/{client}", ""), obj{"role": "editor"})
	assert.Equal(t, http.StatusForbidden, code, out)
	assert.Equal(t, before, a.room())
}
