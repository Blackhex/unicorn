# Ruby binding

This workspace supports Windows hosts and Windows guests only. The upstream
installation instructions below are retained for historical reference; they
are not a supported workspace build route. See
[Windows compilation](../../docs/COMPILE.md) for the core engine. A Windows
Ruby binding installation has not been validated by these workflows.

# Historical upstream installation

## Software requirements

### Linux
- ruby >= 1.9.3
- rubygems
- make
- gcc

### Mac OS
- ruby >= 1.9.3
- rubygems
- make
- XCode

## Install unicorn
 * cd path_to_unicorn
 * ./make.sh install

## Install ruby binding
 * cd bindings/ruby
 * make install
    