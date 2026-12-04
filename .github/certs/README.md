Apple's Developer ID intermediate certificates (public; https://www.apple.com/certificateauthority/),
imported into the macOS signing keychain by ci.yml ("Import Apple Developer ID cert ..."), so codesign can
build the chain on a runner whose keychains lack them (the studio: its SystemRootCertificates has only the
2012 one; GitHub's images carry both). Pinned by SHA-256 in that step; both verify against Apple Root CA.

- DeveloperIDG2CA.cer: CN=Developer ID Certification Authority, OU=G2 (until 2031-09-17)
  f16cd3c54c7f83cea4bf1a3e6a0819c8aaa8e4a1528fd144715f350643d2df3a
- DeveloperIDCA.cer: CN=Developer ID Certification Authority (until 2027-02-01)
  7afc9d01a62f03a2de9637936d4afe68090d2de18d03f29c88cfb0b1ba63587f
