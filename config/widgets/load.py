"""Trusted example adapter: no dependencies, network access, or device identifiers."""
from os import getloadavg

print(f"{getloadavg()[0]:.1f}")
