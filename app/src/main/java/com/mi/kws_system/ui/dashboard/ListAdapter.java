package com.mi.kws_system.ui.dashboard;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Bitmap;
import android.text.Html;
import android.text.TextUtils.TruncateAt;
import android.util.Log;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

import com.mi.kws_system.R;
import com.mi.kws_system.ui.home.HomeFragment;

import java.util.ArrayList;
import java.util.Objects;

public class ListAdapter extends BaseAdapter {
    private static final String TAG = "XCX " + "CaseListAdapter";
    private final ArrayList<String>  data;
    private final Context context;
    private final String location;
    private final LayoutInflater mInflater;
    private int mCurrentItem = 10000;
    @SuppressLint("SdCardPath")
    public ListAdapter(Context context, ArrayList<String> jsons) {
        this.context = context;
        this.data = new ArrayList<String>();
        this.data.addAll(jsons);
        this.mInflater = LayoutInflater.from(context);
        this.location = context.getExternalFilesDir("/sdcard/").getAbsolutePath() + "/jsons";
    }

    @Override
    public int getCount() {
        // TODO Auto-generated method stub
        if(data==null) return 0;
        return data.size();
    }

    @Override
    public Object getItem(int position) {
        // TODO Auto-generated method stub
        return data.get(position);
    }

    @Override
    public long getItemId(int position) {
        // TODO Auto-generated method stub
        return position;
    }
    //
    public void setCurrentItem(int currentItem) {
        this.mCurrentItem = currentItem;
    }

    public static final class ViewHolder {
        public ImageView pic;
        public TextView saying;
        public SeekBar process;
        public CheckBox select;
    }

    @SuppressLint("SetTextI18n")
    @Override
    public View getView(int position, View convertView, ViewGroup parent) {
        // TODO Auto-generated method stub
        ViewHolder itemView = null;
        Log.v("ListAdapter", "getView " + position + " " + convertView);
        final String item = data.get(position);

        if (convertView == null) {
            convertView = mInflater.inflate(R.layout.list_case_item, null);

            itemView = new ViewHolder();

            itemView.pic =   (ImageView) convertView.findViewById(R.id.caseImage);
            itemView.saying = (TextView) convertView.findViewById(R.id.caseTxt);
            itemView.process = (SeekBar) convertView.findViewById(R.id.caseSeekBar);
            itemView.select = (CheckBox) convertView.findViewById(R.id.caseCheckBox);

            convertView.setOnClickListener(new View.OnClickListener() {
                @Override
                public void onClick(View view) {
                    TextView saying = (TextView) view.findViewById(R.id.caseTxt);
                    HomeFragment.songs.add((String) saying.getText());
                    Log.e(TAG, "setOnClickListener " + (String) saying.getText());

                    HomeFragment.self.onPlaybackEvent(
                            (LinearLayout) view.findViewById(R.id.listCaseItem));
                }
            });
            itemView.select.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
                @Override
                public void onCheckedChanged(CompoundButton compoundButton, boolean b) {
                    LinearLayout parent = (LinearLayout) compoundButton.getParent();
                    LinearLayout sub = (LinearLayout) parent.getChildAt(1);
                    Log.e(TAG, "setOnCheckedChangeListener " + ((TextView) sub.getChildAt(0)).getText() );
                }
            });

            itemView.saying.setText(item);

            itemView.select.setChecked(false);

            itemView.process.setProgress( 0 );

            itemView.pic.setImageResource(R.drawable.ollama);

            convertView.setTag(itemView); // 绑定ViewHolder对象
        }else{
            itemView = (ViewHolder)convertView.getTag();
        }
        if (mCurrentItem == position) {
            Log.d(TAG, "clicked at " + position);
            itemView.saying.setText("reflashed");
            itemView.saying.setGravity(Gravity.CENTER);
        }
        return convertView;
    }

    @Override
    public int getItemViewType(int position) {
        String dataBean = data.get(position);
        return 0;
    }
    @Override
    public int getViewTypeCount() {
        return 4;
    }
}
