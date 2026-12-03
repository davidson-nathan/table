package table

import (
	"path/filepath"
	"strings"
)

type Mode uint8

const (
	ModeCsv Mode = iota
	ModeTsv
	ModeAuto
)

type HeaderMode uint8

const (
	HeaderAbsent HeaderMode = iota
	HeaderPresent
)

type RaggedPolicy uint8

const (
	RaggedError RaggedPolicy = iota
	RaggedPadEmpty
	RaggedTruncate
)

type Options struct {
	Mode   Mode
	Header HeaderMode
	Ragged RaggedPolicy
	Limits Limits
}

func DefaultOptions() Options {
	return Options{Mode: ModeCsv, Header: HeaderAbsent, Ragged: RaggedError, Limits: DefaultLimits()}
}

func normalizeOptions(opts Options, allowAuto bool) (Options, *Error) {
	limits, err := normalizeLimits(opts.Limits)
	if err != nil {
		return Options{}, err
	}
	opts.Limits = limits
	if opts.Mode == ModeAuto && !allowAuto || opts.Mode != ModeCsv && opts.Mode != ModeTsv && opts.Mode != ModeAuto {
		return Options{}, enforceDiagnosticBudget(newError(CategoryInvalidMode), opts.Limits)
	}
	if opts.Header != HeaderAbsent && opts.Header != HeaderPresent || opts.Ragged != RaggedError && opts.Ragged != RaggedPadEmpty && opts.Ragged != RaggedTruncate {
		return Options{}, enforceDiagnosticBudget(newError(CategoryInvalidMode), opts.Limits)
	}
	return opts, nil
}

func resolveFileMode(path string, mode Mode) (Mode, *Error) {
	if mode != ModeAuto {
		if mode != ModeCsv && mode != ModeTsv {
			return 0, newError(CategoryInvalidMode)
		}
		return mode, nil
	}
	switch strings.ToLower(filepath.Ext(path)) {
	case ".csv":
		return ModeCsv, nil
	case ".tsv":
		return ModeTsv, nil
	default:
		return 0, newError(CategoryInvalidMode)
	}
}
