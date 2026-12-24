#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-3.0-or-later
# Generate include/csolve/<layer>/<header>.hpp shim headers that re-export the
# canonical headers in src/ and app/. The shim lets new code spell includes
# as `#include "csolve/<layer>/<header>.hpp"` while keeping every old
# `#include "<header>.hpp"` working through the existing src/ / app/ include
# directories. Run once after introducing a new public header.
#
# usage: tools/gen_include_shims.pl
use strict;
use warnings;

my %groups = (
    core   => [
        qw(
            args basis batch common console crc32 depol design ensemble inverse
            kernels linalg measurement mixture monotone parallel pch prepare
            profile progress run_reporter service smoothing spectra spline
            stats strutil types
        ),
    ],
    data   => [
        qw(
            embedded embedded_detail json json_value tables batch_write
        ),
    ],
    render => [
        qw(
            plot plot_internal report report_doc batch_report
        ),
    ],
    app    => [
        qw(
            batch_run export_service platform_paths policy process_memory
            run_controller stage_name view_models worker_thread workspace_json
            workspace_state
        ),
    ],
);

my %src_dir = (
    core   => 'src',
    data   => 'src',
    render => 'src',
    app    => 'app',
);

for my $layer (qw(core data render app)) {
    my $src = $src_dir{$layer};
    for my $name (@{ $groups{$layer} }) {
        my $path = "include/csolve/$layer/$name.hpp";
        open my $fh, '>', $path or die "open $path: $!";
        print $fh <<"END";
// SPDX-License-Identifier: GPL-3.0-or-later
// Shim re-export. New code should spell `#include "csolve/$layer/$name.hpp"`;
// old `#include "$name.hpp"` keeps working through the src/ and app/ include
// directories. The real header is the single source of truth.
#pragma once
#include "../../../$src/$name.hpp"
END
        close $fh;
        print "wrote $path\n";
    }
}
