## Language and Libraries

Use C, with the GLib family of libraries. Use libsoup for the networking, json-glib for encoding.

Build with Meson.

## Architecture

A server that can set up games, and runs them, asking the clients for their actions.

The clients can be either humans using a GUI or bots just responding directly.

The server should require a secret to start a game, and then a game should require a secret to join (a secret that the player initiating the game sets).

There is no need for anything to be persisted.

It is fine to use GObject if it makes the design cleaner, but it is not a requirement.



