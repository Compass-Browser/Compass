package auth_test

import (
	"crypto/ed25519"
	"crypto/rand"
	"encoding/base64"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"github.com/stretchr/testify/assert"
	"github.com/stretchr/testify/require"

	"github.com/brave/go-sync/auth"
	"github.com/brave/go-sync/auth/authtest"
)

// A token speaks only for the chain whose key signed it: another chain's ID
// (its public key, which every member of a room sees) is no way in.
func TestATokenIsItsOwnChainsOnly(t *testing.T) {
	parts := func() []string {
		_, key, err := ed25519.GenerateKey(rand.Reader)
		require.NoError(t, err)
		token, _ := authtest.TokenFor(key, time.Now().UnixMilli())
		plain, err := base64.URLEncoding.DecodeString(token)
		require.NoError(t, err)
		return strings.Split(string(plain), "|")
	}
	mine, theirs := parts(), parts()
	require.Len(t, mine, 3)
	later, _ := authtest.TokenFor(ed25519.NewKeyFromSeed(make([]byte, ed25519.SeedSize)), time.Now().UnixMilli()+1000)
	laterPlain, err := base64.URLEncoding.DecodeString(later)
	require.NoError(t, err)

	for name, plain := range map[string][]string{
		"another chain's ID":             {mine[0], mine[1], theirs[2]},
		"another chain's signature":      {mine[0], theirs[1], mine[2]},
		"another time":                   {strings.Split(string(laterPlain), "|")[0], mine[1], mine[2]},
		"a key that's cut short":         {mine[0], mine[1], mine[2][:62]},
		"a key that's too long":          {mine[0], mine[1], mine[2] + "00"},
		"no signature":                   {mine[0], strings.Repeat("00", ed25519.SignatureSize), mine[2]},
		"a signature that's cut short":   {mine[0], mine[1][:64], mine[2]},
		"a second chain after the first": {mine[0], mine[1], mine[2], theirs[2]},
	} {
		token := base64.URLEncoding.EncodeToString([]byte(strings.Join(plain, "|")))
		req := httptest.NewRequest("GET", "/", nil)
		req.Header.Set("Authorization", "Bearer "+token)
		id, err := auth.Authorize(req)
		require.Error(t, err, name)
		assert.Empty(t, id, name)
		id, _, err = auth.AuthorizeRooms(nil, nil)(req)
		require.Error(t, err, name)
		assert.Empty(t, id, name)
		id, err = auth.AuthenticateLinkedToken(token)
		require.Error(t, err, name)
		assert.Empty(t, id, name)
	}
}
