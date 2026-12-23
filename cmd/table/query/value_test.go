package query

import (
	"reflect"
	"testing"
)

func TestObjectStoresKeysInInsertionOrder(t *testing.T) {
	o := NewObject()
	o.Set("z", 1.0)
	o.Set("a", 2.0)
	o.Set("m", 3.0)

	if got, want := o.Keys(), []string{"z", "a", "m"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("Keys() = %#v, want %#v", got, want)
	}
	if o.Len() != 3 {
		t.Fatalf("Len() = %d, want 3", o.Len())
	}
	if value, ok := o.Get("a"); !ok || value != 2.0 {
		t.Fatalf("Get(a) = %v, %t, want 2, true", value, ok)
	}
	if _, ok := o.Get("missing"); ok {
		t.Fatal("Get(missing) reported a value")
	}
}

func TestObjectSetUpdatesWithoutReordering(t *testing.T) {
	o := NewObject()
	o.Set("b", 1.0)
	o.Set("a", 2.0)
	o.Set("b", 3.0)

	if got, want := o.Keys(), []string{"b", "a"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("Keys() = %#v, want %#v", got, want)
	}
	if value, _ := o.Get("b"); value != 3.0 {
		t.Fatalf("Get(b) = %v, want 3", value)
	}
	if o.Len() != 2 {
		t.Fatalf("Len() = %d, want 2", o.Len())
	}
}

func TestObjectSortKeys(t *testing.T) {
	o := object("z", 1.0, "a", 2.0, "m", 3.0)
	o.SortKeys()

	if got, want := o.Keys(), []string{"a", "m", "z"}; !reflect.DeepEqual(got, want) {
		t.Fatalf("Keys() = %#v, want %#v", got, want)
	}
	if value, _ := o.Get("z"); value != 1.0 {
		t.Fatalf("Get(z) = %v, want 1", value)
	}
}

func TestObjectZeroAndNilValues(t *testing.T) {
	var zero Object
	zero.Set("a", 1.0)
	if value, ok := zero.Get("a"); !ok || value != 1.0 {
		t.Fatalf("zero object Get(a) = %v, %t, want 1, true", value, ok)
	}

	var nilObject *Object
	if nilObject.Len() != 0 {
		t.Fatalf("nil object Len() = %d, want 0", nilObject.Len())
	}
	if nilObject.Keys() != nil {
		t.Fatalf("nil object Keys() = %#v, want nil", nilObject.Keys())
	}
	if _, ok := nilObject.Get("a"); ok {
		t.Fatal("nil object Get(a) reported a value")
	}
	nilObject.SortKeys()
	if Kind(nilObject) != "object" {
		t.Fatalf("Kind(nil object) = %q, want object", Kind(nilObject))
	}
}

func TestKind(t *testing.T) {
	cases := []struct {
		name  string
		value any
		want  string
	}{
		{"null", nil, "null"},
		{"boolean", true, "boolean"},
		{"number", 1.0, "number"},
		{"string", "x", "string"},
		{"array", []any{}, "array"},
		{"object", NewObject(), "object"},
		{"nil object", (*Object)(nil), "object"},
		{"unsupported", map[string]any{}, "null"},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := Kind(c.value); got != c.want {
				t.Fatalf("Kind(%#v) = %q, want %q", c.value, got, c.want)
			}
		})
	}
}

func TestCompare(t *testing.T) {
	cases := []struct {
		name string
		a    any
		b    any
		want int
	}{
		{"equal nulls", nil, nil, 0},
		{"null before boolean", nil, false, -1},
		{"null before number", nil, 0.0, -1},
		{"null before string", nil, "", -1},
		{"null before array", nil, []any{}, -1},
		{"null before object", nil, NewObject(), -1},
		{"false before true", false, true, -1},
		{"true after false", true, false, 1},
		{"equal booleans", true, true, 0},
		{"numbers", 1.0, 2.0, -1},
		{"equal numbers", 2.0, 2.0, 0},
		{"strings", "a", "b", -1},
		{"string byte order", "é", "z", 1},
		{"array prefix", []any{1.0}, []any{1.0, 0.0}, -1},
		{"array element", []any{1.0, 2.0}, []any{1.0, 3.0}, -1},
		{"array longer", []any{2.0}, []any{1.0, 9.0}, 1},
		{"objects by key", object("a", 1.0), object("b", 1.0), -1},
		{"objects by value", object("a", 1.0), object("a", 2.0), -1},
		{"objects ignore stored order", object("b", 1.0, "a", 2.0), object("a", 2.0, "b", 1.0), 0},
		{"object length", object("a", 1.0), object("a", 1.0, "b", 2.0), -1},
		{"array before object", []any{}, NewObject(), -1},
		{"boolean before number", true, 0.0, -1},
		{"number before string", 1.0, "1", -1},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := Compare(c.a, c.b); got != c.want {
				t.Fatalf("Compare(%#v, %#v) = %d, want %d", c.a, c.b, got, c.want)
			}
		})
	}
}

func TestEqual(t *testing.T) {
	cases := []struct {
		name string
		a    any
		b    any
		want bool
	}{
		{"same kinds and values", 1.0, 1.0, true},
		{"different numbers", 1.0, 2.0, false},
		{"same strings", "a", "a", true},
		{"different kinds", 1.0, "1", false},
		{"arrays", []any{1.0, 2.0}, []any{1.0, 2.0}, true},
		{"objects regardless of order", object("b", 1.0, "a", 2.0), object("a", 2.0, "b", 1.0), true},
		{"nulls", nil, nil, true},
		{"null and false", nil, false, false},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := Equal(c.a, c.b); got != c.want {
				t.Fatalf("Equal(%#v, %#v) = %t, want %t", c.a, c.b, got, c.want)
			}
		})
	}
}

func TestTruthy(t *testing.T) {
	cases := []struct {
		name  string
		value any
		want  bool
	}{
		{"null", nil, false},
		{"false", false, false},
		{"true", true, true},
		{"zero", 0.0, true},
		{"empty string", "", true},
		{"empty array", []any{}, true},
		{"empty object", NewObject(), true},
		{"string", "x", true},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			if got := Truthy(c.value); got != c.want {
				t.Fatalf("Truthy(%#v) = %t, want %t", c.value, got, c.want)
			}
		})
	}
}
