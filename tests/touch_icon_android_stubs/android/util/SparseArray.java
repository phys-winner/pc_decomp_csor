package android.util;
import java.util.ArrayList;
import java.util.TreeMap;
public final class SparseArray<E> {
    private final TreeMap<Integer,E> values=new TreeMap<>();
    public E get(int key){return values.get(key);}
    public void put(int key,E value){values.put(key,value);}
    public int size(){return values.size();}
    public void removeAt(int index){values.remove(new ArrayList<>(values.keySet()).get(index));}
}
