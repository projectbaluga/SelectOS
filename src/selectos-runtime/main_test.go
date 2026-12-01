//go:build linux
package main
import("encoding/json";"testing")
func TestUnknownLegacyKey(t *testing.T){var c Config;b:=[]byte("{\"brand\":{\"name\":\"SelectOS\"},\"domain\":\"legacy.invalid\",\"default\":\"Ubuntu\",\"os\":[{\"match\":\"ubuntu\"}]}");if e:=json.Unmarshal(b,&c);e!=nil{t.Fatal(e)};if c.Brand.Name!="SelectOS"||c.Default!="Ubuntu"||len(c.OS)!=1{t.Fatalf("%+v",c)}}
func TestHidden(t *testing.T){if !hidden([]string{"win"},"Windows 11"){t.Fatal("expected match")};if hidden([]string{"ubuntu"},"Windows"){t.Fatal("unexpected match")}}
